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

#include "DSP/Mastering/StereoWidthEffect.h"

#include "../../Detail/AllocationCounter.h"
#include "DSP/Framework/EffectRegistry.h"
#include "MasteringTestSignals.h"

#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr double widthRate = 48000.0;
constexpr int widthBlock = 256;

/** A stereo sine that is pure side (right = -left). */
juce::AudioBuffer<float> sideSine(int length, double frequency)
{
    auto buffer = masteringtest::sine(2, length, frequency, 0.25, widthRate);
    buffer.applyGain(1, 0, length, -1.0f);
    return buffer;
}

float largestDifference(const juce::AudioBuffer<float>& buffer, float rightSign)
{
    float largest = 0.0f;
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        largest = std::max(largest, std::abs(buffer.getSample(0, i) - rightSign * buffer.getSample(1, i)));
    return largest;
}
} // namespace

class StereoWidthEffectTests : public juce::UnitTest
{
public:
    StereoWidthEffectTests() : juce::UnitTest("StereoWidthEffect", "GEdit") {}

    void runTest() override
    {
        beginTest("Descriptor, registration and parameters");
        {
            StereoWidthEffect effect;
            expectEquals(effect.getDescriptor().id, juce::String("gedit.width"));
            expect(EffectRegistry::instance().contains("gedit.width"));
            expectEquals(effect.parameters().size(), 3);
            expectEquals(effect.parameters().find("bass_mono")->getText(), juce::String("Off"));
            expectEquals(effect.parameters().find("balance")->getText(), juce::String("Centre"));
            expectEquals(effect.parameters().find("balance")->toText(-30.0f), juce::String("30% Mid"));
        }

        beginTest("The defaults are a bit-exact passthrough; mono input is untouched");
        {
            StereoWidthEffect effect;
            effect.prepare({widthRate, widthBlock, 2});
            const auto input = masteringtest::noise(2, 8192, 0.8f);
            auto output = input;
            masteringtest::processInBlocks(effect, output, widthBlock);
            expect(masteringtest::identical(input, output));

            StereoWidthEffect monoEffect;
            monoEffect.parameters().find("width")->setValue(0.0f);
            monoEffect.prepare({widthRate, widthBlock, 1});
            const auto monoInput = masteringtest::noise(1, 4096, 0.8f);
            auto monoOutput = monoInput;
            masteringtest::processInBlocks(monoEffect, monoOutput, widthBlock);
            expect(masteringtest::identical(monoInput, monoOutput));
        }

        beginTest("Width 0 % is mono and 200 % doubles the side");
        {
            StereoWidthEffect narrow;
            narrow.parameters().find("width")->setValue(0.0f);
            narrow.prepare({widthRate, widthBlock, 2});
            auto buffer = masteringtest::noise(2, 8192, 0.8f);
            masteringtest::processInBlocks(narrow, buffer, widthBlock);
            expect(largestDifference(buffer, 1.0f) < 1.0e-6f);

            StereoWidthEffect wide;
            wide.parameters().find("width")->setValue(200.0f);
            wide.prepare({widthRate, widthBlock, 2});
            const auto input = masteringtest::noise(2, 8192, 0.4f);
            auto output = input;
            masteringtest::processInBlocks(wide, output, widthBlock);
            float error = 0.0f;
            for (int i = 0; i < 8192; ++i)
            {
                const auto l = input.getSample(0, i), r = input.getSample(1, i);
                const auto mid = (l + r) * 0.5f, side = (l - r) * 0.5f;
                error = std::max(error, std::abs(output.getSample(0, i) - (mid + 2.0f * side)));
                error = std::max(error, std::abs(output.getSample(1, i) - (mid - 2.0f * side)));
            }
            expect(error < 1.0e-5f);
        }

        beginTest("Bass mono removes the side below its frequency and keeps it above");
        {
            StereoWidthEffect effect;
            effect.parameters().find("bass_mono")->setValue(150.0f);
            effect.prepare({widthRate, widthBlock, 2});
            const int length = 72000;
            const int window = 19200; // 0.4 s: whole periods of 40 Hz and 2 kHz

            auto low = sideSine(length, 40.0);
            const auto lowInput = low;
            masteringtest::processInBlocks(effect, low, widthBlock);
            expect(masteringtest::rmsDb(low, 0, length - window, length) -
                       masteringtest::rmsDb(lowInput, 0, length - window, length) <
                   -30.0);

            effect.reset();
            auto high = sideSine(length, 2000.0);
            const auto highInput = high;
            masteringtest::processInBlocks(effect, high, widthBlock);
            expectWithinAbsoluteError(masteringtest::rmsDb(high, 0, length - window, length) -
                                          masteringtest::rmsDb(highInput, 0, length - window, length),
                                      0.0, 0.1);

            // The mid signal is not filtered at all.
            effect.reset();
            auto mid = masteringtest::sine(2, length, 40.0, 0.25, widthRate);
            const auto midInput = mid;
            masteringtest::processInBlocks(effect, mid, widthBlock);
            float error = 0.0f;
            for (int i = 0; i < length; ++i)
                error = std::max(error, std::abs(mid.getSample(0, i) - midInput.getSample(0, i)));
            expect(error < 1.0e-6f);
        }

        beginTest("M/S balance at the extremes keeps only the mid or only the side");
        {
            StereoWidthEffect midOnly;
            midOnly.parameters().find("balance")->setValue(-100.0f);
            midOnly.prepare({widthRate, widthBlock, 2});
            auto buffer = masteringtest::noise(2, 4096, 0.8f);
            masteringtest::processInBlocks(midOnly, buffer, widthBlock);
            expect(largestDifference(buffer, 1.0f) < 1.0e-6f);

            StereoWidthEffect sideOnly;
            sideOnly.parameters().find("balance")->setValue(100.0f);
            sideOnly.prepare({widthRate, widthBlock, 2});
            auto other = masteringtest::noise(2, 4096, 0.8f);
            masteringtest::processInBlocks(sideOnly, other, widthBlock);
            expect(largestDifference(other, -1.0f) < 1.0e-6f);
        }

        beginTest("Deterministic across instances and block sizes");
        {
            StereoWidthEffect first, second;
            for (auto* effect : {&first, &second})
            {
                effect->parameters().find("width")->setValue(140.0f);
                effect->parameters().find("bass_mono")->setValue(100.0f);
                effect->parameters().find("balance")->setValue(10.0f);
            }
            first.prepare({widthRate, 512, 2});
            second.prepare({widthRate, 512, 2});
            const auto input = masteringtest::noise(2, 20000, 0.8f);
            auto a = input;
            auto b = input;
            masteringtest::processInBlocks(first, a, 512);
            masteringtest::processInBlocks(second, b, 77);
            expect(masteringtest::identical(a, b));
        }

        beginTest("process() does not allocate");
        {
            StereoWidthEffect effect;
            effect.prepare({widthRate, widthBlock, 2});
            auto buffer = masteringtest::noise(2, widthBlock * 8, 0.9f);
            auto& widthParameter = *effect.parameters().find("width");
            auto& bassParameter = *effect.parameters().find("bass_mono");
            ::gedit::test::ScopedAllocationCounter counter;
            widthParameter.setValue(150.0f);
            bassParameter.setValue(120.0f);
            masteringtest::processInBlocks(effect, buffer, widthBlock);
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
        }
    }
};

static StereoWidthEffectTests stereoWidthEffectTests;

} // namespace gedit::dsp
