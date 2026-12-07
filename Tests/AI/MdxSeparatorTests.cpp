/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "AI/Separation/MdxSeparator.h"
#include "AI/Separation/ModelCatalogue.h"

#include "Core/Jobs/Job.h"
#include "IO/ModelStore.h"

#include "../IO/Detail/TestHelpers.h"

#include <cmath>
#include <complex>

namespace gedit::ai
{

class MdxSeparatorTests : public juce::UnitTest
{
public:
    MdxSeparatorTests() : juce::UnitTest("MdxSeparator", "GEdit") {}

    // A small MDX layout (the real one is 7680 / 1024 / 3072 / 256): 240 = 15 x 16 needs vDSP's
    // mixed-radix DFT, like 7680 does.
    static MdxParameters smallParameters()
    {
        MdxParameters p;
        p.modelId = "test";
        p.fftSize = 240;
        p.hopSize = 60;
        p.dimF = 100;
        p.dimT = 32;
        p.compensate = 1.0f;
        return p;
    }

    static juce::AudioBuffer<float> makeNoise(int length, juce::int64 seed)
    {
        juce::Random random(seed);
        juce::AudioBuffer<float> buffer(2, length);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < length; ++i)
                buffer.setSample(c, i, random.nextFloat() * 2.0f - 1.0f);
        return buffer;
    }

    void runTest() override
    {
        beginTest("The DFT matches numpy.fft.rfft and irfft");
        {
            const int n = 240;
            MdxSpectral spectral(n, 60);
            expect(spectral.isValid());

            std::vector<float> x(static_cast<size_t>(n));
            juce::Random random(1);
            for (auto& v : x)
                v = random.nextFloat() * 2.0f - 1.0f;

            std::vector<float> bins(static_cast<size_t>(spectral.getNumBins()) * 2);
            spectral.forward(x.data(), bins.data());
            double worst = 0.0;
            for (int k = 0; k <= n / 2; ++k)
            {
                std::complex<double> expected;
                for (int t = 0; t < n; ++t)
                    expected += static_cast<double>(x[static_cast<size_t>(t)]) *
                                std::polar(1.0, -2.0 * juce::MathConstants<double>::pi * k * t / n);
                worst =
                    std::max(worst, std::abs(expected - std::complex<double>(bins[static_cast<size_t>(2 * k)],
                                                                             bins[static_cast<size_t>(2 * k + 1)])));
            }
            expectLessThan(worst, 1.0e-3);

            std::vector<float> back(static_cast<size_t>(n));
            spectral.inverse(bins.data(), back.data());
            float roundTrip = 0.0f;
            for (size_t i = 0; i < back.size(); ++i)
                roundTrip = std::max(roundTrip, std::abs(back[i] - x[i]));
            expectLessThan(roundTrip, 1.0e-5f);
        }

        beginTest("istft(stft(x)) gives x back");
        {
            MdxSpectral spectral(240, 60);
            const int length = 60 * 31;
            const auto noise = makeNoise(length, 2);
            const int frames = 1 + length / 60;
            const auto bins = static_cast<size_t>(spectral.getNumBins());
            std::vector<float> re(bins * static_cast<size_t>(frames)), im(re.size()), out(static_cast<size_t>(length));
            spectral.stft(noise.getReadPointer(0), length, spectral.getNumBins(), re.data(), im.data(),
                          static_cast<size_t>(frames));
            spectral.istft(re.data(), im.data(), spectral.getNumBins(), static_cast<size_t>(frames), frames,
                           out.data());
            float worst = 0.0f;
            for (int i = 0; i < length; ++i)
                worst = std::max(worst, std::abs(out[static_cast<size_t>(i)] - noise.getSample(0, i)));
            expectLessThan(worst, 1.0e-5f);
        }

        beginTest("Stems sum to the mix and keep its length and timing");
        {
            const auto params = smallParameters();
            // Halves every bin: the primary stem should be half the (band-limited) mix, in place.
            MdxSeparator separator(params,
                                   [](const std::vector<float>& in, std::vector<float>& out, const std::atomic<bool>*)
                                   {
                                       out.resize(in.size());
                                       for (size_t i = 0; i < in.size(); ++i)
                                           out[i] = 0.5f * in[i];
                                       return juce::Result::ok();
                                   });
            expect(separator.getStems() == std::vector<Stem>{Stem::vocals, Stem::instrumental});

            const int length = 10007;
            // Bin 20 of 240 at 44.1 kHz: well inside the bins the network sees (3 .. 99).
            const auto mix = io::makeSines({3675.0, 3675.0}, length, 44100.0, 0.5f);
            std::vector<juce::AudioBuffer<float>> stems;
            double lastProgress = 0.0;
            const auto result =
                separator.separate(mix, stems, nullptr, [&lastProgress](double p) { lastProgress = p; });
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(lastProgress, 1.0);
            expectEquals(static_cast<int>(stems.size()), 2);

            float nullError = 0.0f, alignError = 0.0f;
            for (const auto& stem : stems)
            {
                expectEquals(stem.getNumChannels(), 2);
                expectEquals(stem.getNumSamples(), length);
            }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < length; ++i)
                {
                    const auto in = mix.getSample(c, i);
                    nullError = std::max(nullError, std::abs(stems[0].getSample(c, i) + stems[1].getSample(c, i) - in));
                    if (i > 500 && i < length - 500)
                        alignError = std::max(alignError, std::abs(stems[0].getSample(c, i) - 0.5f * in));
                }
            expectLessThan(nullError, 1.0e-6f);
            expectLessThan(alignError, 0.01f);
        }

        beginTest("Cancelling stops the separation");
        {
            MdxSeparator separator(smallParameters(),
                                   [](const std::vector<float>& in, std::vector<float>& out, const std::atomic<bool>*)
                                   {
                                       out = in;
                                       return juce::Result::ok();
                                   });
            std::atomic<bool> cancel{true};
            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = separator.separate(makeNoise(5000, 3), stems, &cancel, {});
            expect(core::Job::isCancelledResult(result));
        }

        beginTest("The catalogue maps both qualities to an installable MDX-Net model");
        {
            for (const auto quality : {StemQuality::fast, StemQuality::ultra})
            {
                const auto models = ModelCatalogue::getModelsFor(quality);
                expectEquals(static_cast<int>(models.size()), 1);
                expect(models[0].url.startsWith("https://"));
                expectEquals(models[0].sha256.length(), 64);
                expect(models[0].sizeBytes > 0);
                expect(ModelCatalogue::getMdxParameters(models[0].id).has_value());
            }

            io::TestDirectory folder;
            const io::ModelStore store(folder.get());
            auto model = ModelCatalogue::getKimVocal2();
            expect(!ModelCatalogue::isInstalled(model, store));
            model.sizeBytes = 3;
            expect(store.write(model.fileName, juce::MemoryBlock("abc", 3)).wasOk());
            expect(ModelCatalogue::isInstalled(model, store));
            model.sizeBytes = 4;
            expect(!ModelCatalogue::isInstalled(model, store));
        }
    }
};

static MdxSeparatorTests mdxSeparatorTests;

} // namespace gedit::ai
