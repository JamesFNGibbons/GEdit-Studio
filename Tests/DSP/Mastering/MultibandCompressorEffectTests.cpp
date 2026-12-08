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

#include "DSP/Mastering/MultibandCompressorEffect.h"

#include "../../Detail/AllocationCounter.h"
#include "DSP/Framework/EffectRegistry.h"
#include "MasteringTestSignals.h"

#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr double multibandRate = 48000.0;
constexpr int multibandBlock = 256;

void set(MultibandCompressorEffect& effect, const juce::String& id, float value)
{
    effect.parameters().find(id)->setValue(value);
}

/** Steady-state gain (dB) of a sine at `frequency`, measured over a whole number of periods. */
double gainAt(MultibandCompressorEffect& effect, double frequency, double amplitude = 0.25)
{
    effect.reset();
    const int length = static_cast<int>(multibandRate * 1.5);
    const int window = static_cast<int>(multibandRate * 0.4);
    const auto input = masteringtest::sine(2, length, frequency, amplitude, multibandRate);
    auto output = input;
    masteringtest::processInBlocks(effect, output, multibandBlock);
    return masteringtest::rmsDb(output, 0, length - window, length) -
           masteringtest::rmsDb(input, 0, length - window, length);
}
} // namespace

class MultibandCompressorEffectTests : public juce::UnitTest
{
public:
    MultibandCompressorEffectTests() : juce::UnitTest("MultibandCompressorEffect", "GEdit") {}

    void runTest() override
    {
        beginTest("Descriptor, registration and parameters");
        {
            MultibandCompressorEffect effect;
            expectEquals(effect.getDescriptor().id, juce::String("gedit.multiband"));
            expect(EffectRegistry::instance().contains("gedit.multiband"));
            expectEquals(effect.parameters().size(), 2 + MultibandCompressorEffect::numBands * 7 + 2);
            for (const auto* id : {"xover_low", "xover_high", "low_threshold", "mid_ratio", "high_attack",
                                   "low_release", "mid_makeup", "high_solo", "low_bypass", "knee", "output"})
                expect(effect.parameters().find(id) != nullptr, id);
        }

        beginTest("Linkwitz-Riley bands sum back flat (within 0.05 dB)");
        {
            MultibandCompressorEffect effect;
            for (int band = 0; band < MultibandCompressorEffect::numBands; ++band)
                set(effect, juce::String(MultibandCompressorEffect::bandPrefix(band)) + "ratio", 1.0f);
            effect.prepare({multibandRate, multibandBlock, 2});
            for (const auto frequency : {25.0, 60.0, 120.0, 300.0, 1000.0, 2500.0, 6000.0, 12000.0, 18000.0})
                expectWithinAbsoluteError(gainAt(effect, frequency), 0.0, 0.05);
        }

        beginTest("Soloing a band isolates it");
        {
            MultibandCompressorEffect effect;
            for (int band = 0; band < MultibandCompressorEffect::numBands; ++band)
                set(effect, juce::String(MultibandCompressorEffect::bandPrefix(band)) + "ratio", 1.0f);
            set(effect, "low_solo", 1.0f);
            effect.prepare({multibandRate, multibandBlock, 2});
            expectWithinAbsoluteError(gainAt(effect, 30.0), 0.0, 0.1);
            expect(gainAt(effect, 6000.0) < -40.0);
        }

        beginTest("Each band compresses on its own and reports its gain reduction");
        {
            MultibandCompressorEffect effect;
            set(effect, "xover_low", 60.0f);
            set(effect, "xover_high", 8000.0f);
            set(effect, "mid_threshold", -40.0f);
            set(effect, "mid_ratio", 4.0f);
            set(effect, "knee", 0.0f);
            effect.prepare({multibandRate, multibandBlock, 2});

            const int length = 48000;
            auto buffer = masteringtest::sine(2, length, 700.0, std::pow(10.0, -10.0 / 20.0), multibandRate);
            masteringtest::processInBlocks(effect, buffer, multibandBlock);
            // Hard knee, 4:1, 30 dB over the threshold: (-10 + 40) * (1 - 1/4) = 22.5 dB at the sine's peak level.
            expectWithinAbsoluteError(static_cast<double>(effect.getGainReductionDb(1)), 22.5, 0.5);
            expectWithinAbsoluteError(static_cast<double>(effect.getGainReductionDb(0)), 0.0, 0.01);
            expectWithinAbsoluteError(static_cast<double>(effect.getGainReductionDb(2)), 0.0, 0.01);
            expectWithinAbsoluteError(masteringtest::peakDb(buffer, 0, length / 2, length), -32.5, 1.5);

            // Bypassing the band lets it through untouched.
            set(effect, "mid_bypass", 1.0f);
            effect.reset();
            auto bypassed = masteringtest::sine(2, length, 700.0, std::pow(10.0, -10.0 / 20.0), multibandRate);
            masteringtest::processInBlocks(effect, bypassed, multibandBlock);
            expectWithinAbsoluteError(masteringtest::peakDb(bypassed, 0, length / 2, length), -10.0, 0.1);
            expectWithinAbsoluteError(static_cast<double>(effect.getGainReductionDb(1)), 0.0, 0.01);
        }

        beginTest("Deterministic across instances and block sizes; crossover sweeps stay finite");
        {
            MultibandCompressorEffect first, second;
            first.prepare({multibandRate, 512, 2});
            second.prepare({multibandRate, 512, 2});
            set(first, "xover_low", 400.0f);
            set(second, "xover_low", 400.0f);
            const auto input = masteringtest::noise(2, 30000, 0.8f);
            auto a = input;
            auto b = input;
            masteringtest::processInBlocks(first, a, 512);
            masteringtest::processInBlocks(second, b, 100);
            expect(masteringtest::identical(a, b));
            expect(!masteringtest::hasNonFinite(a));
        }

        beginTest("process() does not allocate");
        {
            MultibandCompressorEffect effect;
            effect.prepare({multibandRate, multibandBlock, 2});
            auto buffer = masteringtest::noise(2, multibandBlock * 8, 0.9f);
            auto& crossover = *effect.parameters().find("xover_high");
            ::gedit::test::ScopedAllocationCounter counter;
            crossover.setValue(5000.0f);
            masteringtest::processInBlocks(effect, buffer, multibandBlock);
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
        }
    }
};

static MultibandCompressorEffectTests multibandCompressorEffectTests;

} // namespace gedit::dsp
