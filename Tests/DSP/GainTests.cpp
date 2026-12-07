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

#include "DSP/Primitives/Gain.h"

#include <juce_core/juce_core.h>

namespace gedit::dsp
{

class GainTests : public juce::UnitTest
{
public:
    GainTests() : juce::UnitTest("Gain", "GEdit") {}

    void runTest() override
    {
        beginTest("Decibels convert to gain, with silence at the floor");
        {
            expectWithinAbsoluteError(decibelsToGain(0.0f), 1.0f, 0.0f);
            expectWithinAbsoluteError(decibelsToGain(-6.0f), 0.501187f, 1.0e-5f);
            expectWithinAbsoluteError(decibelsToGain(20.0f), 10.0f, 1.0e-4f);
            expectWithinAbsoluteError(decibelsToGain(minusInfinityDb), 0.0f, 0.0f);
            expectWithinAbsoluteError(decibelsToGain(-500.0f), 0.0f, 0.0f);
            expectWithinAbsoluteError(decibelsToGain(-60.0f, -60.0f), 0.0f, 0.0f);
            expectWithinAbsoluteError(decibelsToGain(-59.0, -60.0), 0.001122, 1.0e-6);
        }

        beginTest("Gain converts to decibels, clamped to the floor");
        {
            expectWithinAbsoluteError(gainToDecibels(1.0f), 0.0f, 0.0f);
            expectWithinAbsoluteError(gainToDecibels(0.5f), -6.0206f, 1.0e-3f);
            expectWithinAbsoluteError(gainToDecibels(0.0f), minusInfinityDb, 0.0f);
            expectWithinAbsoluteError(gainToDecibels(-1.0f), minusInfinityDb, 0.0f);
            expectWithinAbsoluteError(gainToDecibels(1.0e-9f), minusInfinityDb, 0.0f);
            expectWithinAbsoluteError(gainToDecibels(0.0f, -60.0f), -60.0f, 0.0f);
            expectWithinAbsoluteError(gainToDecibels(decibelsToGain(-12.5f)), -12.5f, 1.0e-4f);
        }

        beginTest("Constant-power pan keeps total power at 1");
        {
            for (int step = -10; step <= 10; ++step)
            {
                const auto gains = constantPowerPan(static_cast<float>(step) / 10.0f);
                expectWithinAbsoluteError(gains.left * gains.left + gains.right * gains.right, 1.0f, 1.0e-6f);
            }

            const auto centre = constantPowerPan(0.0f);
            expectWithinAbsoluteError(centre.left, 0.70710678f, 1.0e-6f);
            expectWithinAbsoluteError(centre.right, 0.70710678f, 1.0e-6f);

            const auto left = constantPowerPan(-1.0f);
            expectWithinAbsoluteError(left.left, 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(left.right, 0.0f, 1.0e-6f);

            const auto beyondRight = constantPowerPan(3.0f);
            expectWithinAbsoluteError(beyondRight.left, 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(beyondRight.right, 1.0f, 1.0e-6f);
        }

        beginTest("Constant-power balance is unity at centre and never boosts");
        {
            const auto centre = constantPowerBalance(0.0f);
            expectWithinAbsoluteError(centre.left, 1.0f, 0.0f);
            expectWithinAbsoluteError(centre.right, 1.0f, 0.0f);

            const auto left = constantPowerBalance(-1.0f);
            expectWithinAbsoluteError(left.left, 1.0f, 0.0f);
            expectWithinAbsoluteError(left.right, 0.0f, 1.0e-6f);

            const auto halfRight = constantPowerBalance(0.5f);
            expectWithinAbsoluteError(halfRight.right, 1.0f, 0.0f);
            expect(halfRight.left > 0.0f && halfRight.left < 1.0f);

            for (int step = -10; step <= 10; ++step)
            {
                const auto gains = constantPowerBalance(static_cast<float>(step) / 10.0f);
                expect(gains.left <= 1.0f && gains.right <= 1.0f);
            }
        }
    }
};

static GainTests gainTests;

} // namespace gedit::dsp
