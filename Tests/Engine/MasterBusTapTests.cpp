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

#include "Engine/MasterBus.h"

#include <vector>

namespace gedit::engine
{

class MasterBusTapTests : public juce::UnitTest
{
public:
    MasterBusTapTests() : juce::UnitTest("MasterBus spectrum tap", "GEdit") {}

    void runTest() override
    {
        constexpr int block = 512;

        beginTest("The tap is silent until enabled, then carries the mono mix");
        {
            MasterBus bus;
            bus.prepare(44100.0, block);
            expectWithinAbsoluteError(bus.getSampleRate(), 44100.0, 1.0e-9);

            juce::AudioBuffer<float> mix(2, block);
            fill(mix, 0.5f, 0.25f);
            bus.processMaster(mix, block);
            std::vector<float> out(static_cast<size_t>(block));
            expect(!bus.readSpectrumTap(MasterBus::TapPoint::preChain, out.data(), block));

            bus.setSpectrumTapEnabled(true);
            fill(mix, 0.5f, 0.25f);
            bus.processMaster(mix, block);
            expect(bus.readSpectrumTap(MasterBus::TapPoint::preChain, out.data(), block));
            expectWithinAbsoluteError(out.front(), 0.375f, 1.0e-6f);
            expectWithinAbsoluteError(out.back(), 0.375f, 1.0e-6f);
            // No chain: the output is the input.
            expect(bus.readSpectrumTap(MasterBus::TapPoint::postChain, out.data(), block));
            expectWithinAbsoluteError(out.back(), 0.375f, 1.0e-6f);
        }

        beginTest("Without a chain every device reports no gain reduction");
        {
            MasterBus bus;
            bus.prepare(48000.0, block);
            juce::AudioBuffer<float> mix(2, block);
            fill(mix, 0.1f, 0.1f);
            bus.processMaster(mix, block);
            expectEquals(bus.getDeviceGainReductionDb(0), 0.0f);
            expectEquals(bus.getDeviceGainReductionDb(-1), 0.0f);
            expectEquals(bus.getDeviceGainReductionDb(MasterBus::maxMeteredDevices), 0.0f);
        }
    }

private:
    static void fill(juce::AudioBuffer<float>& buffer, float left, float right)
    {
        juce::FloatVectorOperations::fill(buffer.getWritePointer(0), left, buffer.getNumSamples());
        juce::FloatVectorOperations::fill(buffer.getWritePointer(1), right, buffer.getNumSamples());
    }
};

static MasterBusTapTests masterBusTapTests;

} // namespace gedit::engine
