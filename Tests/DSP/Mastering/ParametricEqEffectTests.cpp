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

#include "DSP/Mastering/ParametricEqEffect.h"

#include "../../Detail/AllocationCounter.h"
#include "DSP/Framework/EffectRegistry.h"
#include "MasteringTestSignals.h"

#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr double eqRate = 48000.0;
constexpr int eqBlock = 256;

void setBand(ParametricEqEffect& eq, int band, ParametricEqEffect::BandType type, float frequency, float gainDb,
             float q, int slope = 1, int mode = 0)
{
    auto& set = eq.parameters();
    set.find(ParametricEqEffect::bandParameterId(band, "enabled"))->setValue(1.0f);
    set.find(ParametricEqEffect::bandParameterId(band, "type"))->setValue(static_cast<float>(type));
    set.find(ParametricEqEffect::bandParameterId(band, "freq"))->setValue(frequency);
    set.find(ParametricEqEffect::bandParameterId(band, "gain"))->setValue(gainDb);
    set.find(ParametricEqEffect::bandParameterId(band, "q"))->setValue(q);
    set.find(ParametricEqEffect::bandParameterId(band, "slope"))->setValue(static_cast<float>(slope));
    set.find(ParametricEqEffect::bandParameterId(band, "mode"))->setValue(static_cast<float>(mode));
}

/** Steady-state gain in dB of `eq` for a sine at `frequency` (on channel 0 of a stereo signal). */
double measureGainDb(ParametricEqEffect& eq, double frequency)
{
    eq.reset();
    const int length = static_cast<int>(eqRate * 1.5);
    const auto input = masteringtest::sine(2, length, frequency, 0.25, eqRate);
    auto output = input;
    masteringtest::processInBlocks(eq, output, eqBlock);
    const auto from = length - static_cast<int>(eqRate * 0.5);
    return masteringtest::rmsDb(output, 0, from, length) - masteringtest::rmsDb(input, 0, from, length);
}
} // namespace

class ParametricEqEffectTests : public juce::UnitTest
{
public:
    ParametricEqEffectTests() : juce::UnitTest("ParametricEqEffect", "GEdit") {}

    void runTest() override
    {
        using Type = ParametricEqEffect::BandType;

        beginTest("Descriptor, registration and parameters");
        {
            ParametricEqEffect eq;
            expectEquals(eq.getDescriptor().id, juce::String("gedit.eq"));
            expect(EffectRegistry::instance().contains("gedit.eq"));
            expectEquals(eq.parameters().size(), ParametricEqEffect::numBands * 7 + 1);
            expect(eq.parameters().find("band8_slope") != nullptr);
            expect(eq.parameters().find("output") != nullptr);
            expectEquals(eq.parameters().find("band1_type")->getText(), juce::String("Low Cut"));
            expectEquals(eq.parameters().find("band5_freq")->toText(2500.0f), juce::String("2.50 kHz"));
        }

        beginTest("Silence in, silence out; all bands off is a passthrough");
        {
            ParametricEqEffect eq;
            eq.prepare({eqRate, eqBlock, 2});
            auto silence = juce::AudioBuffer<float>(2, 4096);
            silence.clear();
            masteringtest::processInBlocks(eq, silence, eqBlock);
            expectWithinAbsoluteError(silence.getMagnitude(0, 4096), 0.0f, 0.0f);

            const auto input = masteringtest::noise(2, 4096, 0.5f);
            auto output = input;
            masteringtest::processInBlocks(eq, output, eqBlock);
            expect(masteringtest::identical(input, output));
        }

        beginTest("Bell gain at its centre frequency");
        {
            for (const auto gainDb : {6.0f, -9.0f, 15.0f})
            {
                ParametricEqEffect eq;
                setBand(eq, 3, Type::bell, 1000.0f, gainDb, 1.0f);
                eq.prepare({eqRate, eqBlock, 2});
                expectWithinAbsoluteError(measureGainDb(eq, 1000.0), static_cast<double>(gainDb), 0.1);
                expectWithinAbsoluteError(static_cast<double>(eq.getBandResponseDb(3, 1000.0)),
                                          static_cast<double>(gainDb), 0.01);
                expectWithinAbsoluteError(measureGainDb(eq, 20.0), 0.0, 0.1);
            }
        }

        beginTest("Shelves: half the gain at the corner, full gain far away");
        {
            ParametricEqEffect low;
            setBand(low, 1, Type::lowShelf, 1000.0f, 8.0f, 0.707f);
            low.prepare({eqRate, eqBlock, 2});
            expectWithinAbsoluteError(measureGainDb(low, 1000.0), 4.0, 0.1);
            expectWithinAbsoluteError(measureGainDb(low, 30.0), 8.0, 0.1);

            ParametricEqEffect high;
            setBand(high, 6, Type::highShelf, 2000.0f, -6.0f, 0.707f);
            high.prepare({eqRate, eqBlock, 2});
            expectWithinAbsoluteError(measureGainDb(high, 2000.0), -3.0, 0.1);
            expectWithinAbsoluteError(measureGainDb(high, 30.0), 0.0, 0.1);
        }

        beginTest("Cuts are -3 dB at the corner at every slope, and steeper slopes cut harder");
        {
            double previousStopband = 0.0;
            for (int slope = 0; slope < 3; ++slope)
            {
                ParametricEqEffect eq;
                setBand(eq, 0, Type::lowCut, 200.0f, 0.0f, 0.70710678f, slope);
                eq.prepare({eqRate, eqBlock, 2});
                expectWithinAbsoluteError(measureGainDb(eq, 200.0), -3.01, 0.1);
                const auto stopband = static_cast<double>(eq.getBandResponseDb(0, 50.0)); // two octaves down
                const auto expected = -12.0 * std::pow(2.0, static_cast<double>(slope)) * 2.0;
                expectWithinAbsoluteError(stopband, expected, 1.5);
                expect(stopband < previousStopband);
                previousStopband = stopband;
            }

            ParametricEqEffect high;
            setBand(high, 7, Type::highCut, 5000.0f, 0.0f, 0.70710678f, 2);
            high.prepare({eqRate, eqBlock, 2});
            expectWithinAbsoluteError(measureGainDb(high, 5000.0), -3.01, 0.1);
            expectWithinAbsoluteError(measureGainDb(high, 100.0), 0.0, 0.1);
        }

        beginTest("Notch removes its frequency");
        {
            ParametricEqEffect eq;
            setBand(eq, 4, Type::notch, 3000.0f, 0.0f, 4.0f);
            eq.prepare({eqRate, eqBlock, 2});
            expect(measureGainDb(eq, 3000.0) < -40.0);
            expectWithinAbsoluteError(measureGainDb(eq, 300.0), 0.0, 0.1);
        }

        beginTest("Mid and Side modes touch only their part of the stereo signal");
        {
            ParametricEqEffect eq;
            setBand(eq, 3, Type::bell, 1000.0f, 12.0f, 1.0f, 1, 2); // side only
            eq.prepare({eqRate, eqBlock, 2});
            const int length = 48000;
            auto mono = masteringtest::sine(2, length, 1000.0, 0.25, eqRate); // pure mid: L == R
            const auto input = mono;
            masteringtest::processInBlocks(eq, mono, eqBlock);
            expectWithinAbsoluteError(masteringtest::rmsDb(mono, 0, 24000, length) -
                                          masteringtest::rmsDb(input, 0, 24000, length),
                                      0.0, 0.01);

            auto sides = masteringtest::sine(2, length, 1000.0, 0.25, eqRate); // pure side: L == -R
            sides.applyGain(1, 0, length, -1.0f);
            const auto sideInput = sides;
            eq.reset();
            masteringtest::processInBlocks(eq, sides, eqBlock);
            expectWithinAbsoluteError(masteringtest::rmsDb(sides, 0, 24000, length) -
                                          masteringtest::rmsDb(sideInput, 0, 24000, length),
                                      12.0, 0.1);
        }

        beginTest("Output gain and the total response");
        {
            ParametricEqEffect eq;
            eq.parameters().find("output")->setValue(-6.0f);
            setBand(eq, 3, Type::bell, 1000.0f, 3.0f, 1.0f);
            eq.prepare({eqRate, eqBlock, 2});
            expectWithinAbsoluteError(measureGainDb(eq, 1000.0), -3.0, 0.1);
            expectWithinAbsoluteError(static_cast<double>(eq.getResponseDb(1000.0)), -3.0, 0.01);
        }

        beginTest("Frequency sweeps have no zipper steps");
        {
            ParametricEqEffect eq;
            setBand(eq, 3, Type::bell, 200.0f, 12.0f, 2.0f);
            eq.prepare({eqRate, eqBlock, 1});
            auto buffer = masteringtest::sine(1, eqBlock * 192, 1000.0, 0.25, eqRate);
            auto& frequency = *eq.parameters().find("band4_freq");
            float largestStep = 0.0f;
            for (int start = 0; start < buffer.getNumSamples(); start += eqBlock)
            {
                if (start % 4096 == 0)
                    frequency.setValue(frequency.getValue() < 1000.0f ? 5000.0f : 200.0f);
                auto block = juce::dsp::AudioBlock<float>(buffer).getSubBlock(static_cast<size_t>(start),
                                                                              static_cast<size_t>(eqBlock));
                eq.process(juce::dsp::ProcessContextReplacing<float>(block));
            }
            for (int i = 1; i < buffer.getNumSamples(); ++i)
                largestStep = std::max(largestStep, std::abs(buffer.getSample(0, i) - buffer.getSample(0, i - 1)));
            // A 1 kHz sine at up to +12 dB (amplitude 1) moves at most 2 pi 1000 / 48000 = 0.13 per sample.
            expect(largestStep < 0.3f, "largest step " + juce::String(largestStep));
            expect(!masteringtest::hasNonFinite(buffer));
        }

        beginTest("Output does not depend on the block size, and two instances agree bit for bit");
        {
            const auto input = masteringtest::noise(2, 20000, 0.5f);
            auto configure = [](ParametricEqEffect& eq)
            {
                setBand(eq, 0, Type::lowCut, 40.0f, 0.0f, 0.707f, 2);
                setBand(eq, 3, Type::bell, 800.0f, -4.0f, 1.5f, 1, 1);
                setBand(eq, 6, Type::highShelf, 9000.0f, 2.0f, 0.707f);
            };
            ParametricEqEffect first, second;
            configure(first);
            configure(second);
            first.prepare({eqRate, 512, 2});
            second.prepare({eqRate, 512, 2});
            auto a = input;
            auto b = input;
            masteringtest::processInBlocks(first, a, 512);
            masteringtest::processInBlocks(second, b, 37);
            expect(masteringtest::identical(a, b));
        }

        beginTest("Save and load round trip");
        {
            ParametricEqEffect eq;
            setBand(eq, 2, Type::highShelf, 4321.0f, -3.5f, 1.2f, 0, 2);
            ParametricEqEffect copy;
            expect(copy.setState(eq.getState()).wasOk());
            for (int i = 0; i < eq.parameters().size(); ++i)
                expectWithinAbsoluteError(copy.parameters()[i].getValue(), eq.parameters()[i].getValue(), 1.0e-6f);
        }

        beginTest("process() does not allocate");
        {
            ParametricEqEffect eq;
            for (int band = 0; band < ParametricEqEffect::numBands; ++band)
                setBand(eq, band, Type::bell, 100.0f * static_cast<float>(band + 1), 3.0f, 1.0f, 1, band % 3);
            eq.prepare({eqRate, eqBlock, 2});
            auto buffer = masteringtest::noise(2, eqBlock * 8, 0.5f);
            auto& frequency = *eq.parameters().find("band2_freq");
            ::gedit::test::ScopedAllocationCounter counter;
            frequency.setValue(1234.0f);
            masteringtest::processInBlocks(eq, buffer, eqBlock);
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
        }
    }
};

static ParametricEqEffectTests parametricEqEffectTests;

} // namespace gedit::dsp
