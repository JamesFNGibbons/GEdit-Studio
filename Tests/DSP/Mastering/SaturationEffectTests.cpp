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

#include "DSP/Mastering/SaturationEffect.h"

#include "../../Detail/AllocationCounter.h"
#include "DSP/Framework/EffectRegistry.h"
#include "MasteringTestSignals.h"

#include <cmath>
#include <complex>
#include <numbers>

namespace gedit::dsp
{

namespace
{
constexpr double saturationRate = 48000.0;
constexpr int saturationBlock = 256;

void set(SaturationEffect& effect, const char* id, float value) { effect.parameters().find(id)->setValue(value); }

/** Magnitude (dB) of one DFT bin at `frequency` over samples [start, start + length) of channel 0. */
double binDb(const juce::AudioBuffer<float>& buffer, double frequency, int start, int length)
{
    std::complex<double> sum;
    for (int i = 0; i < length; ++i)
        sum += static_cast<double>(buffer.getSample(0, start + i)) *
               std::polar(1.0, -2.0 * std::numbers::pi * frequency * static_cast<double>(i) / saturationRate);
    return 20.0 * std::log10(std::max(std::abs(sum) / static_cast<double>(length), 1.0e-15));
}

int loudestIndex(const juce::AudioBuffer<float>& buffer)
{
    int loudest = 0;
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        if (std::abs(buffer.getSample(0, i)) > std::abs(buffer.getSample(0, loudest)))
            loudest = i;
    return loudest;
}
} // namespace

class SaturationEffectTests : public juce::UnitTest
{
public:
    SaturationEffectTests() : juce::UnitTest("SaturationEffect", "GEdit") {}

    void runTest() override
    {
        beginTest("Descriptor, registration and parameters");
        {
            SaturationEffect effect;
            expectEquals(effect.getDescriptor().id, juce::String("gedit.saturation"));
            expect(EffectRegistry::instance().contains("gedit.saturation"));
            expectEquals(effect.parameters().size(), 5);
            for (const auto* id : {"drive", "type", "mix", "output", "oversampling"})
                expect(effect.parameters().find(id) != nullptr, id);
            expectEquals(effect.parameters().find("type")->getText(), juce::String("Tape"));
            expectEquals(effect.parameters().find("oversampling")->getText(), juce::String("4x"));
        }

        beginTest("The curves have unity small-signal gain and stay bounded");
        {
            using Type = SaturationEffect::Type;
            for (const auto curve : {Type::tape, Type::tube, Type::softClip})
            {
                expectWithinAbsoluteError(SaturationEffect::shape(curve, 1.0e-4f) * 1.0e4f, 1.0f, 1.0e-3f);
                expect(std::abs(SaturationEffect::shape(curve, 1000.0f)) < 1.5f);
                expect(std::abs(SaturationEffect::shape(curve, -1000.0f)) < 1.5f);
            }
            expectWithinAbsoluteError(SaturationEffect::shape(Type::softClip, 1.5f), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(SaturationEffect::shape(Type::softClip, 3.0f), 1.0f, 0.0f);
            // The tube curve is asymmetric (even harmonics).
            expect(std::abs(SaturationEffect::shape(Type::tube, 2.0f) + SaturationEffect::shape(Type::tube, -2.0f)) >
                   0.1f);
        }

        beginTest("Latency is reported, the same at 2x and 4x, and the audio is delayed by exactly that");
        {
            for (const auto factor : {0.0f, 1.0f})
            {
                SaturationEffect effect;
                set(effect, "oversampling", factor);
                set(effect, "drive", 0.0f);
                effect.prepare({saturationRate, saturationBlock, 1});
                const auto latency = effect.getLatencySamples();
                expect(latency > 0);

                juce::AudioBuffer<float> buffer(1, 4096);
                buffer.clear();
                buffer.setSample(0, 100, 0.01f);
                masteringtest::processInBlocks(effect, buffer, saturationBlock);
                expectEquals(loudestIndex(buffer), 100 + latency);
            }
            SaturationEffect twice, fourTimes;
            set(twice, "oversampling", 0.0f);
            twice.prepare({saturationRate, saturationBlock, 2});
            fourTimes.prepare({saturationRate, saturationBlock, 2});
            expectEquals(twice.getLatencySamples(), fourTimes.getLatencySamples());
        }

        beginTest("Mix at 0 % nulls against the input delayed by the latency");
        {
            SaturationEffect effect;
            set(effect, "mix", 0.0f);
            set(effect, "drive", 30.0f);
            effect.prepare({saturationRate, saturationBlock, 2});
            const auto latency = effect.getLatencySamples();
            const auto input = masteringtest::noise(2, 10000, 0.9f);
            auto output = input;
            masteringtest::processInBlocks(effect, output, saturationBlock);
            bool nulls = true;
            for (int channel = 0; channel < 2; ++channel)
            {
                for (int i = 0; i < latency; ++i)
                    nulls = nulls && std::abs(output.getSample(channel, i)) <= 0.0f;
                for (int i = latency; i < 10000; ++i)
                    nulls =
                        nulls && std::abs(output.getSample(channel, i) - input.getSample(channel, i - latency)) <= 0.0f;
            }
            expect(nulls);
        }

        beginTest("No NaN or infinity, even when driven hard; silence stays silent");
        {
            for (int curve = 0; curve < 3; ++curve)
            {
                SaturationEffect effect;
                set(effect, "type", static_cast<float>(curve));
                set(effect, "drive", 36.0f);
                set(effect, "output", 24.0f);
                effect.prepare({saturationRate, saturationBlock, 2});
                auto loud = masteringtest::noise(2, 20000, 30.0f);
                masteringtest::processInBlocks(effect, loud, saturationBlock);
                expect(!masteringtest::hasNonFinite(loud));
            }

            SaturationEffect effect;
            effect.prepare({saturationRate, saturationBlock, 2});
            juce::AudioBuffer<float> silence(2, 4096);
            silence.clear();
            masteringtest::processInBlocks(effect, silence, saturationBlock);
            expect(silence.getMagnitude(0, 4096) < 1.0e-7f);
        }

        beginTest("Oversampling keeps the harmonics of a 15 kHz tone from aliasing into the audio band");
        {
            for (const auto factor : {0.0f, 1.0f})
            {
                SaturationEffect effect;
                set(effect, "oversampling", factor);
                set(effect, "drive", 6.0f);
                effect.prepare({saturationRate, saturationBlock, 1});
                const int length = 48000;
                auto buffer = masteringtest::sine(1, length, 15000.0, 0.5, saturationRate);
                masteringtest::processInBlocks(effect, buffer, saturationBlock);
                const int window = 19200; // whole periods of 3 and 15 kHz
                const auto fundamental = binDb(buffer, 15000.0, length - window, window);
                // Without oversampling the 3rd harmonic (45 kHz) would fold back to 3 kHz at about -25 dB.
                expect(binDb(buffer, 3000.0, length - window, window) - fundamental < -70.0);
            }
        }

        beginTest("Deterministic across instances and block sizes");
        {
            SaturationEffect first, second;
            set(first, "type", 1.0f);
            set(second, "type", 1.0f);
            first.prepare({saturationRate, 512, 2});
            second.prepare({saturationRate, 512, 2});
            const auto input = masteringtest::noise(2, 20000, 0.8f);
            auto a = input;
            auto b = input;
            masteringtest::processInBlocks(first, a, 512);
            masteringtest::processInBlocks(second, b, 512);
            expect(masteringtest::identical(a, b));
        }

        beginTest("process() does not allocate");
        {
            SaturationEffect effect;
            effect.prepare({saturationRate, saturationBlock, 2});
            auto buffer = masteringtest::noise(2, saturationBlock * 8, 0.9f);
            auto& driveParameter = *effect.parameters().find("drive");
            auto& factorParameter = *effect.parameters().find("oversampling");
            ::gedit::test::ScopedAllocationCounter counter;
            driveParameter.setValue(20.0f);
            masteringtest::processInBlocks(effect, buffer, saturationBlock);
            factorParameter.setValue(0.0f);
            masteringtest::processInBlocks(effect, buffer, saturationBlock);
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
        }
    }
};

static SaturationEffectTests saturationEffectTests;

} // namespace gedit::dsp
