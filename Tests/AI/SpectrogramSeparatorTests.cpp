/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include "AI/Separation/ModelCatalogue.h"
#include "AI/Separation/SpectrogramSeparator.h"

#include "Core/Jobs/Job.h"

#include <cmath>
#include <vector>

namespace gedit::ai
{

/** The HT Demucs and SCNet separators (Unblend's exports), with stand-in networks instead of models:
    the framing of their spectrograms, the plumbing of their tensors, and the three-quality catalogue. */
class SpectrogramSeparatorTests : public juce::UnitTest
{
public:
    SpectrogramSeparatorTests() : juce::UnitTest("SpectrogramSeparator", "GEdit") {}

    // Tiny geometries (the real ones are n_fft 4096, hop 1024): n_fft 16, hop 4, 100-sample chunks.
    // HT Demucs: le = 25 frames of 8 bins. SCNet: 8 trailing zeros (108 = 27 hops), 28 frames of 9 bins.
    static SpectrogramModelParameters smallParameters(SpectrogramFamily family)
    {
        SpectrogramModelParameters p;
        p.modelId = "test";
        p.family = family;
        p.fftSize = 16;
        p.winLength = 16;
        p.hopSize = 4;
        p.segmentSamples = 100;
        p.window = family == SpectrogramFamily::scnet ? dsp::StftWindow::rectangular : dsp::StftWindow::hann;
        p.trackNormalization = family == SpectrogramFamily::htDemucs;
        return p;
    }

    static juce::AudioBuffer<float> makeNoise(int length, juce::int64 seed, float gain = 1.0f, float offset = 0.0f)
    {
        juce::Random random(seed);
        juce::AudioBuffer<float> buffer(2, length);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < length; ++i)
                buffer.setSample(c, i, (random.nextFloat() * 2.0f - 1.0f) * gain + offset);
        return buffer;
    }

    /** Low sines (no energy near Nyquist), different per channel. */
    static juce::AudioBuffer<float> makeTones(int length)
    {
        juce::AudioBuffer<float> buffer(2, length);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < length; ++i)
            {
                const auto t = static_cast<double>(i) / 44100.0;
                const auto value = 0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * (220.0 + 110.0 * c) * t) +
                                   0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * 1250.0 * t);
                buffer.setSample(c, i, static_cast<float>(value));
            }
        return buffer;
    }

    /** The largest |a[c][i] * gain - b[c][i]| over samples [from, to). */
    static float maxError(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, float gain = 1.0f,
                          int from = 0, int to = -1)
    {
        const auto end = to < 0 ? a.getNumSamples() : to;
        float worst = 0.0f;
        for (int c = 0; c < a.getNumChannels(); ++c)
            for (int i = from; i < end; ++i)
                worst = juce::jmax(worst, std::abs(a.getSample(c, i) * gain - b.getSample(c, i)));
        return worst;
    }

    /** A stand-in network: every stem's spectrogram is `specGain` x the input's, and (HT Demucs) every
        stem's waveform `waveGain` x the input's, with stem s scaled by (s + 1) when `scaleByStem`. Checks
        the tensor sizes against `p` on every call. */
    SpectrogramSeparator::Network makeNetwork(const SpectrogramModelParameters& p, float specGain, float waveGain,
                                              bool scaleByStem, int* calls = nullptr)
    {
        const auto plane = p.getPlaneSize();
        const auto numStems = static_cast<size_t>(p.numStems);
        const auto wave = p.hasWaveBranch() ? 2 * static_cast<size_t>(p.segmentSamples) : size_t{0};
        return [this, plane, numStems, wave, specGain, waveGain, scaleByStem,
                calls](std::span<const float> real, std::span<const float> imag, std::span<const float> audio,
                       std::vector<float>& outReal, std::vector<float>& outImag, std::vector<float>& outWave,
                       const std::atomic<bool>*)
        {
            if (calls != nullptr)
                ++*calls;
            expectEquals(static_cast<int>(real.size()), static_cast<int>(plane));
            expectEquals(static_cast<int>(imag.size()), static_cast<int>(plane));
            expectEquals(static_cast<int>(audio.size()), static_cast<int>(wave));
            expectEquals(static_cast<int>(outReal.size()), static_cast<int>(numStems * plane));
            expectEquals(static_cast<int>(outImag.size()), static_cast<int>(numStems * plane));
            expectEquals(static_cast<int>(outWave.size()), static_cast<int>(numStems * wave));
            if (real.size() != plane || audio.size() != wave || outReal.size() != numStems * plane ||
                outWave.size() != numStems * wave)
                return juce::Result::fail("wrong sizes");

            for (size_t s = 0; s < numStems; ++s)
            {
                const auto gain = scaleByStem ? static_cast<float>(s + 1) : 1.0f;
                for (size_t i = 0; i < plane; ++i)
                {
                    outReal[s * plane + i] = real[i] * specGain * gain;
                    outImag[s * plane + i] = imag[i] * specGain * gain;
                }
                for (size_t i = 0; i < wave; ++i)
                    outWave[s * wave + i] = audio[i] * waveGain * gain;
            }
            return juce::Result::ok();
        };
    }

    void runTest() override
    {
        beginTest("Unblend's framing: HT Demucs 336 x 2048 from 347136 samples, SCNet 476 x 2049 from 486400");
        {
            const auto demucs = ModelCatalogue::getSpectrogramParameters(ModelCatalogue::getHtDemucs().id);
            expect(demucs.has_value());
            if (demucs.has_value())
            {
                expect(demucs->validate().wasOk(), demucs->validate().getErrorMessage());
                expect(demucs->family == SpectrogramFamily::htDemucs);
                expectEquals(demucs->segmentSamples, 343980);
                expectEquals(demucs->getStftPadding(), 1536);
                expectEquals(demucs->getTransformSamples(), 347136);
                expectEquals(demucs->getNumFrames(), 336);
                expectEquals(demucs->getNumBins(), 2048);
                expectEquals(demucs->getStep(), 257985);
                expect(demucs->trackNormalization);
                expect(demucs->window == dsp::StftWindow::hann);
            }

            const auto scnet = ModelCatalogue::getSpectrogramParameters(ModelCatalogue::getScnetXl().id);
            expect(scnet.has_value());
            if (scnet.has_value())
            {
                expect(scnet->validate().wasOk(), scnet->validate().getErrorMessage());
                expect(scnet->family == SpectrogramFamily::scnet);
                expectEquals(scnet->getStftPadding(), 1300);
                expectEquals(scnet->getTransformSamples(), 486400);
                expectEquals(scnet->getNumFrames(), 476);
                expectEquals(scnet->getNumBins(), 2049);
                expectEquals(scnet->getStep(), 363825);
                expect(!scnet->trackNormalization);
                expect(scnet->window == dsp::StftWindow::rectangular);
            }

            // unblend/scnet.py stft_padding: an odd number of hops.
            expectEquals(SpectrogramModelParameters::getScnetPadding(485100, 1024), 1300);
            expectEquals(SpectrogramModelParameters::getScnetPadding(100, 4), 8);
            expectEquals(SpectrogramModelParameters::getScnetPadding(101, 4), 7);

            const auto small = smallParameters(SpectrogramFamily::htDemucs);
            expectEquals(small.getNumFrames(), 25);
            expectEquals(small.getNumBins(), 8);
            expectEquals(small.getTransformSamples(), 112);
            const auto smallScnet = smallParameters(SpectrogramFamily::scnet);
            expectEquals(smallScnet.getTransformSamples(), 108);
            expectEquals(smallScnet.getNumFrames(), 28);
            expectEquals(smallScnet.getNumBins(), 9);

            std::vector<Stem> stems;
            expect(small.getStems(stems).wasOk());
            expect(stems == std::vector<Stem>{Stem::drums, Stem::bass, Stem::other, Stem::vocals, Stem::instrumental});
        }

        beginTest("Unblend metadata configures the parameters; other families and framings fail");
        {
            InferenceSession::Metadata demucs{{"model_family", "demucs"},
                                              {"sample_rate", "44100"},
                                              {"audio_channels", "2"},
                                              {"segment_samples", "343980"},
                                              {"stft_n_fft", "4096"},
                                              {"stft_hop_length", "1024"},
                                              {"stft_win_length", "4096"},
                                              {"stft_normalized", "true"},
                                              {"stft_window", "hann"},
                                              {"stft_pad_samples", "1536"},
                                              {"stft_frame_trim", "2"},
                                              {"external_normalization", "true"},
                                              {"sources", "[\"drums\", \"bass\", \"other\", \"vocals\"]"}};
            auto p = smallParameters(SpectrogramFamily::htDemucs);
            const auto applied = p.applyMetadata(demucs);
            expect(applied.wasOk(), applied.getErrorMessage());
            expectEquals(p.fftSize, 4096);
            expectEquals(p.segmentSamples, 343980);
            expectEquals(p.getNumFrames(), 336);
            expect(p.trackNormalization && p.normalized);

            const auto demucsFails = [this, &demucs](const char* key, const char* value)
            {
                auto metadata = demucs;
                metadata[key] = value;
                auto q = smallParameters(SpectrogramFamily::htDemucs);
                expect(q.applyMetadata(metadata).failed(), juce::String(key) + " = " + value);
            };
            demucsFails("model_family", "scnet");
            demucsFails("stft_window", "none");
            demucsFails("stft_frame_trim", "3");
            demucsFails("stft_pad_samples", "1024");
            demucsFails("sample_rate", "48000");
            demucsFails("stft_hop_length", "512"); // n_fft must be 4 hops
            demucsFails("sources", "[\"kazoo\"]");

            InferenceSession::Metadata scnet{{"model_family", "scnet"},
                                             {"sample_rate", "44100"},
                                             {"audio_channels", "2"},
                                             {"segment_samples", "486400"},
                                             {"logical_segment_samples", "485100"},
                                             {"stft_pad_samples", "1300"},
                                             {"stft_n_fft", "4096"},
                                             {"stft_hop_length", "1024"},
                                             {"stft_win_length", "4096"},
                                             {"stft_normalized", "true"},
                                             {"stft_window", "none"},
                                             {"external_normalization", "false"},
                                             {"sources", "[\"drums\", \"bass\", \"other\", \"vocals\"]"}};
            auto s = smallParameters(SpectrogramFamily::scnet);
            s.window = dsp::StftWindow::hann;
            const auto scnetApplied = s.applyMetadata(scnet);
            expect(scnetApplied.wasOk(), scnetApplied.getErrorMessage());
            expectEquals(s.segmentSamples, 485100);
            expectEquals(s.getTransformSamples(), 486400);
            expect(s.window == dsp::StftWindow::rectangular);

            auto mismatched = scnet;
            mismatched["segment_samples"] = "486401";
            auto t = smallParameters(SpectrogramFamily::scnet);
            expect(t.applyMetadata(mismatched).failed());
            mismatched = scnet;
            mismatched["model_family"] = "demucs";
            expect(t.applyMetadata(mismatched).failed());
        }

        beginTest("SCNet XL's transform (rectangular, normalised, padded) inverts exactly");
        {
            const auto p = *ModelCatalogue::getSpectrogramParameters(ModelCatalogue::getScnetXl().id);
            SpectrogramTransform transform(p);
            const auto chunk = makeNoise(p.segmentSamples, 7);
            std::vector<float> real(p.getPlaneSize()), imag(p.getPlaneSize());
            transform.analyse(chunk, real, imag);
            juce::AudioBuffer<float> back(2, p.segmentSamples);
            transform.synthesise(real, imag, back.getArrayOfWritePointers());
            expectLessThan(maxError(back, chunk), 1.0e-4f);
        }

        beginTest("HT Demucs' transform inverts away from the chunk edges, and is planar [C, F, T]");
        {
            const auto p = *ModelCatalogue::getSpectrogramParameters(ModelCatalogue::getHtDemucs().id);
            SpectrogramTransform transform(p);
            const auto chunk = makeTones(p.segmentSamples);
            std::vector<float> real(p.getPlaneSize()), imag(p.getPlaneSize());
            transform.analyse(chunk, real, imag);
            juce::AudioBuffer<float> back(2, p.segmentSamples);
            transform.synthesise(real, imag, back.getArrayOfWritePointers());
            // Demucs drops the outer two frames on each side (and the top bin), so the first and last
            // few hops are only partly rebuilt by the spectrogram branch: the waveform branch covers them.
            expectLessThan(maxError(back, chunk, 1.0f, 3 * p.hopSize, p.segmentSamples - 3 * p.hopSize), 1.0e-3f);

            // A sine on bin 40 in the left channel only: its energy is in channel 0's plane, at bin 40.
            juce::AudioBuffer<float> left(2, p.segmentSamples);
            left.clear();
            for (int i = 0; i < p.segmentSamples; ++i)
                left.setSample(0, i,
                               static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 40.0 *
                                                           static_cast<double>(i) / p.fftSize)));
            transform.analyse(left, real, imag);
            const auto bins = static_cast<size_t>(p.getNumBins()), frames = static_cast<size_t>(p.getNumFrames());
            const auto magnitude = [&](size_t channel, size_t bin)
            {
                const auto i = (channel * bins + bin) * frames + frames / 2;
                return std::hypot(real[i], imag[i]);
            };
            expectGreaterThan(magnitude(0, 40), 10.0f);
            expectLessThan(magnitude(0, 60), 0.01f * magnitude(0, 40));
            expectLessThan(magnitude(1, 40), 1.0e-4f);
        }

        beginTest("HT Demucs: the waveform branch passes through, chunked and normalised, and in stem order");
        {
            const auto p = smallParameters(SpectrogramFamily::htDemucs);
            const auto mix = makeNoise(1000, 1, 0.2f, 0.3f); // many chunks, with a DC offset to normalise
            int calls = 0;
            SpectrogramSeparator separator(p, makeNetwork(p, 0.0f, 1.0f, false, &calls));
            std::vector<juce::AudioBuffer<float>> stems;
            double lastProgress = 0.0;
            const auto result =
                separator.separate(mix, stems, nullptr, [&lastProgress](double done) { lastProgress = done; });
            expect(result.wasOk(), result.getErrorMessage());
            expect(calls > 10);
            expectEquals(lastProgress, 1.0);
            expectEquals(static_cast<int>(stems.size()), 5);
            for (size_t s = 0; s < 4 && s < stems.size(); ++s)
            {
                expectEquals(stems[s].getNumSamples(), mix.getNumSamples());
                expectLessThan(maxError(stems[s], mix), 1.0e-4f);
            }
            // The instrumental is the mix minus the vocals, exactly.
            if (stems.size() == 5)
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < mix.getNumSamples(); ++i)
                        expectEquals(stems[4].getSample(c, i), mix.getSample(c, i) - stems[3].getSample(c, i));

            // Streamed (no track normalisation): stem s is (s + 1) x the mix, so the [S, C, L] order shows.
            SpectrogramSeparator streamed(p, makeNetwork(p, 0.0f, 1.0f, true));
            int readPosition = 0;
            std::vector<juce::AudioBuffer<float>> written(5, juce::AudioBuffer<float>(2, mix.getNumSamples()));
            int writePosition = 0;
            const auto ran = streamed.separateStream(
                mix.getNumSamples(),
                [&](juce::AudioBuffer<float>& dest, int destStart, int count)
                {
                    const auto available = juce::jlimit(0, count, mix.getNumSamples() - readPosition);
                    for (int c = 0; c < 2; ++c)
                    {
                        if (available > 0)
                            dest.copyFrom(c, destStart, mix, c, readPosition, available);
                        if (available < count)
                            dest.clear(c, destStart + available, count - available);
                    }
                    readPosition += available;
                    return juce::Result::ok();
                },
                [&](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int count)
                {
                    for (size_t s = 0; s < blocks.size() && s < written.size(); ++s)
                        for (int c = 0; c < 2; ++c)
                            written[s].copyFrom(c, writePosition, blocks[s], c, start, count);
                    writePosition += count;
                    return juce::Result::ok();
                },
                nullptr, {});
            expect(ran.wasOk(), ran.getErrorMessage());
            expectEquals(writePosition, mix.getNumSamples());
            for (size_t s = 0; s < 4; ++s)
                expectLessThan(maxError(mix, written[s], static_cast<float>(s + 1)), 1.0e-4f);
        }

        beginTest("HT Demucs normalises the whole track for the network (separate), not a stream");
        {
            const auto p = smallParameters(SpectrogramFamily::htDemucs);
            const auto mix = makeNoise(1000, 2, 0.2f, 0.3f);
            double meanSum = 0.0;
            int chunks = 0;
            auto inner = makeNetwork(p, 0.0f, 1.0f, false);
            auto watching = [&meanSum, &chunks, inner](std::span<const float> real, std::span<const float> imag,
                                                       std::span<const float> audio, std::vector<float>& outReal,
                                                       std::vector<float>& outImag, std::vector<float>& outWave,
                                                       const std::atomic<bool>* cancel)
            {
                double sum = 0.0;
                for (const auto sample : audio)
                    sum += static_cast<double>(sample);
                meanSum += sum / static_cast<double>(juce::jmax(size_t{1}, audio.size()));
                ++chunks;
                return inner(real, imag, audio, outReal, outImag, outWave, cancel);
            };
            SpectrogramSeparator separator(p, watching);
            std::vector<juce::AudioBuffer<float>> stems;
            expect(separator.separate(mix, stems, nullptr, {}).wasOk());
            // The offset is 0.3 against noise of std ~0.12: normalised, the chunks average near 0.
            expect(chunks > 0);
            expectLessThan(std::abs(meanSum / juce::jmax(1, chunks)), 0.1);
            if (!stems.empty())
                expectLessThan(maxError(stems[0], mix), 1.0e-4f);

            // A stream isn't normalised: the network sees the offset.
            meanSum = 0.0;
            chunks = 0;
            int readPosition = 0;
            const auto streamed = separator.separateStream(
                mix.getNumSamples(),
                [&](juce::AudioBuffer<float>& dest, int destStart, int count)
                {
                    const auto available = juce::jlimit(0, count, mix.getNumSamples() - readPosition);
                    for (int c = 0; c < 2; ++c)
                    {
                        if (available > 0)
                            dest.copyFrom(c, destStart, mix, c, readPosition, available);
                        if (available < count)
                            dest.clear(c, destStart + available, count - available);
                    }
                    readPosition += available;
                    return juce::Result::ok();
                },
                [](const std::vector<juce::AudioBuffer<float>>&, int, int) { return juce::Result::ok(); }, nullptr, {});
            expect(streamed.wasOk(), streamed.getErrorMessage());
            expectGreaterThan(meanSum / juce::jmax(1, chunks), 0.2);
        }

        beginTest("HT Demucs adds the waveform branch to the spectrogram branch");
        {
            const auto p = smallParameters(SpectrogramFamily::htDemucs);
            const auto mix = makeNoise(600, 3, 0.5f);
            const auto runWith = [&](float specGain, float waveGain)
            {
                std::vector<juce::AudioBuffer<float>> stems;
                // Without the track normalisation the whole chain is linear.
                auto q = p;
                q.trackNormalization = false;
                SpectrogramSeparator linear(q, makeNetwork(q, specGain, waveGain, false));
                expect(linear.separate(mix, stems, nullptr, {}).wasOk());
                return stems;
            };
            const auto spectral = runWith(1.0f, 0.0f);
            const auto waveform = runWith(0.0f, 1.0f);
            const auto both = runWith(1.0f, 1.0f);
            for (size_t s = 0; s < 4; ++s)
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < mix.getNumSamples(); ++i)
                        expectWithinAbsoluteError(both[s].getSample(c, i),
                                                  spectral[s].getSample(c, i) + waveform[s].getSample(c, i), 1.0e-4f);
        }

        beginTest("SCNet: STFT -> identity -> iSTFT gives the mix back through the chunking");
        {
            const auto p = smallParameters(SpectrogramFamily::scnet);
            const auto mix = makeNoise(1000, 4);
            int calls = 0;
            SpectrogramSeparator separator(p, makeNetwork(p, 1.0f, 0.0f, true, &calls));
            expect(separator.getStems() ==
                   std::vector<Stem>{Stem::drums, Stem::bass, Stem::other, Stem::vocals, Stem::instrumental});
            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = separator.separate(mix, stems, nullptr, {});
            expect(result.wasOk(), result.getErrorMessage());
            expect(calls > 10);
            expectEquals(static_cast<int>(stems.size()), 5);
            for (size_t s = 0; s < 4 && s < stems.size(); ++s)
                expectLessThan(maxError(mix, stems[s], static_cast<float>(s + 1)), 1.0e-4f);
        }

        beginTest("A cancelled or unloaded separation stops cleanly");
        {
            const auto p = smallParameters(SpectrogramFamily::scnet);
            SpectrogramSeparator separator(p, makeNetwork(p, 1.0f, 0.0f, false));
            std::atomic<bool> cancel{true};
            std::vector<juce::AudioBuffer<float>> stems;
            expect(core::Job::isCancelledResult(separator.separate(makeNoise(500, 5), stems, &cancel, {})));

            SpectrogramSeparator empty(p, {});
            expect(empty.separate(makeNoise(500, 5), stems, nullptr, {}).failed());

            auto bad = p;
            bad.fftSize = 12;
            SpectrogramSeparator invalid(bad, makeNetwork(p, 1.0f, 0.0f, false));
            expect(invalid.separate(makeNoise(500, 5), stems, nullptr, {}).failed());
        }

        beginTest("Three qualities: HT Demucs for fast, SCNet XL for balanced, the RoFormers for ultra");
        {
            const auto fast = ModelCatalogue::getModelsFor(StemQuality::fast);
            const auto balanced = ModelCatalogue::getModelsFor(StemQuality::balanced);
            const auto ultra = ModelCatalogue::getModelsFor(StemQuality::ultra);
            expectEquals(static_cast<int>(fast.size()), 1);
            expectEquals(static_cast<int>(balanced.size()), 1);
            expectEquals(static_cast<int>(ultra.size()), 3);
            if (fast.size() == 1 && balanced.size() == 1)
            {
                expectEquals(fast[0].id, juce::String("htdemucs"));
                expectEquals(fast[0].fileName, juce::String("htdemucs_fp16.onnx"));
                expectEquals(fast[0].sha256,
                             juce::String("742a4f8594a48d6306da303b8b2dd8be2b54389b88557db034408b436effd775"));
                expectEquals(fast[0].sizeBytes, juce::int64{85034606});
                expectEquals(balanced[0].id, juce::String("scnet-xl-wide-v5"));
                expectEquals(balanced[0].fileName, juce::String("scnet_xl_wide_v5_fp16.onnx"));
                expectEquals(balanced[0].sha256,
                             juce::String("d97f0e7d945bfa46a32dca5b3dcd231003ff7f14fc9ab676637e4adab77b91c7"));
                expectEquals(balanced[0].sizeBytes, juce::int64{114857118});
                for (const auto& model : {fast[0], balanced[0]})
                {
                    expect(model.url.startsWith("https://huggingface.co/Ryan5453/unblend/resolve/"));
                    expect(model.url.endsWith("/" + model.fileName));
                    expect(ModelCatalogue::findModel(model.id).has_value());

                    double rate = 0.0;
                    std::vector<Stem> stems;
                    expect(ModelCatalogue::describeModel(model, rate, stems).wasOk());
                    expectWithinAbsoluteError(rate, 44100.0, 1.0e-9);
                    expect(stems ==
                           std::vector<Stem>{Stem::drums, Stem::bass, Stem::other, Stem::vocals, Stem::instrumental});
                }
            }
            expectEquals(ultra[0].id, ModelCatalogue::getSixStemModel().id);

            expectEquals(static_cast<int>(ModelCatalogue::getPipelineFor(StemQuality::fast).size()), 1);
            expectEquals(static_cast<int>(ModelCatalogue::getPipelineFor(StemQuality::balanced).size()), 1);
            expectEquals(static_cast<int>(ModelCatalogue::getPipelineFor(StemQuality::ultra).size()), 3);

            // Guitar and piano only at ultra.
            expect(isStemAvailable(StemQuality::ultra, Stem::guitar));
            expect(!isStemAvailable(StemQuality::fast, Stem::piano));
            expect(!isStemAvailable(StemQuality::balanced, Stem::guitar));
            expect(isStemAvailable(StemQuality::balanced, Stem::instrumental));

            // HT Demucs may use the GPU; SCNet XL stays on the CPU whatever is offered.
            const auto htDemucs = ModelCatalogue::getHtDemucs().id;
            const auto scnet = ModelCatalogue::getScnetXl().id;
            expect(ModelCatalogue::canUseGpu(htDemucs));
            expect(!ModelCatalogue::canUseGpu(scnet));
            for (const auto& id : {htDemucs, scnet})
            {
                const auto cpu = ModelCatalogue::getInferenceOptions(id);
                expect(cpu.preferredProvider == ExecutionProvider::cpu, id);
                expect(!cpu.useCpuMemoryArena, id);
            }
            expect(ModelCatalogue::getInferenceOptions(htDemucs, ExecutionProvider::webGpu, {}).preferredProvider ==
                   ExecutionProvider::webGpu);
            expect(ModelCatalogue::getInferenceOptions(scnet, ExecutionProvider::webGpu, {}).preferredProvider ==
                   ExecutionProvider::cpu);
            expect(ModelCatalogue::getInferenceOptions(scnet, ExecutionProvider::coreml, {}).preferredProvider ==
                   ExecutionProvider::cpu);
        }

        beginTest("Stored qualities: names, and the numbers older versions wrote, still load");
        {
            // The two original values keep their numbers.
            expectEquals(static_cast<int>(StemQuality::fast), 0);
            expectEquals(static_cast<int>(StemQuality::ultra), 1);
            expectEquals(static_cast<int>(StemQuality::balanced), 2);

            for (const auto quality : getStemQualities())
                expect(stemQualityFromId(getStemQualityId(quality)) == quality);
            expect(stemQualityFromId("0") == StemQuality::fast);
            expect(stemQualityFromId("1") == StemQuality::ultra);
            expect(stemQualityFromId("2") == StemQuality::balanced);
            expect(stemQualityFromId(" Ultra ") == StemQuality::ultra);
            expect(stemQualityFromId("FAST") == StemQuality::fast);
            expect(!stemQualityFromId("turbo").has_value());
            expect(!stemQualityFromId({}).has_value());

            expectEquals(static_cast<int>(getStemQualityIndex(StemQuality::fast)), 0);
            expectEquals(static_cast<int>(getStemQualityIndex(StemQuality::balanced)), 1);
            expectEquals(static_cast<int>(getStemQualityIndex(StemQuality::ultra)), 2);
        }
    }
};

static SpectrogramSeparatorTests spectrogramSeparatorTests;

} // namespace gedit::ai
