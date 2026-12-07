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

#include "DSP/Primitives/Fade.h"

namespace gedit::dsp
{

class FadeTests : public juce::UnitTest
{
public:
    FadeTests() : juce::UnitTest("Fade", "GEdit") {}

    void runTest() override
    {
        beginTest("Fade curves start at 0 and end at 1, clamped outside [0, 1]");
        {
            static_assert(linearFadeGain(0.25f) > 0.24f && linearFadeGain(0.25f) < 0.26f);
            expectWithinAbsoluteError(linearFadeGain(0.0f), 0.0f, 0.0f);
            expectWithinAbsoluteError(linearFadeGain(1.0f), 1.0f, 0.0f);
            expectWithinAbsoluteError(linearFadeGain(-1.0f), 0.0f, 0.0f);
            expectWithinAbsoluteError(linearFadeGain(2.0f), 1.0f, 0.0f);
            expectWithinAbsoluteError(equalPowerFadeGain(0.0f), 0.0f, 0.0f);
            expectWithinAbsoluteError(equalPowerFadeGain(1.0f), 1.0f, 1.0e-7f);
            expectWithinAbsoluteError(equalPowerFadeGain(0.5f), 0.70710678f, 1.0e-6f);
        }

        beginTest("Fade-outs mirror fade-ins");
        {
            for (const auto shape : {FadeShape::linear, FadeShape::equalPower})
            {
                expectWithinAbsoluteError(fadeGain(shape, FadeDirection::out, 0.0f), 1.0f, 1.0e-7f);
                expectWithinAbsoluteError(fadeGain(shape, FadeDirection::out, 1.0f), 0.0f, 1.0e-7f);
                expectWithinAbsoluteError(fadeGain(shape, FadeDirection::out, 0.3f),
                                          fadeGain(shape, FadeDirection::in, 0.7f), 1.0e-6f);
            }
        }

        beginTest("Equal-power crossfade keeps constant power");
        {
            for (int step = 0; step <= 10; ++step)
            {
                const auto t = static_cast<float>(step) / 10.0f;
                const auto in = fadeGain(FadeShape::equalPower, FadeDirection::in, t);
                const auto out = fadeGain(FadeShape::equalPower, FadeDirection::out, t);
                expectWithinAbsoluteError(in * in + out * out, 1.0f, 1.0e-6f);
            }
        }

        beginTest("fadeGainAt: position within a fade of any length");
        {
            expectWithinAbsoluteError(fadeGainAt(FadeShape::linear, 0.0, 100.0), 0.0f, 0.0f);
            expectWithinAbsoluteError(fadeGainAt(FadeShape::linear, 25.0, 100.0), 0.25f, 1.0e-7f);
            expectWithinAbsoluteError(fadeGainAt(FadeShape::linear, 100.0, 100.0), 1.0f, 0.0f);
            expectWithinAbsoluteError(fadeGainAt(FadeShape::linear, 500.0, 100.0), 1.0f, 0.0f);
            expectWithinAbsoluteError(fadeGainAt(FadeShape::linear, -5.0, 100.0), 0.0f, 0.0f);
            expectWithinAbsoluteError(fadeGainAt(FadeShape::equalPower, 0.05, 0.1), 0.70710678f, 1.0e-6f);
            expectWithinAbsoluteError(fadeGainAt(FadeShape::equalPower, 3.0, 0.0), 1.0f, 0.0f); // no fade

            // A fade-in and a fade-out (distance to its end) over the same stretch keep constant power.
            for (double d = 0.0; d <= 48.0; d += 4.0)
            {
                const auto in = fadeGainAt(FadeShape::equalPower, d, 48.0);
                const auto out = fadeGainAt(FadeShape::equalPower, 48.0 - d, 48.0);
                expectWithinAbsoluteError(in * in + out * out, 1.0f, 1.0e-6f);
                expectWithinAbsoluteError(fadeGainAt(FadeShape::linear, d, 48.0) +
                                              fadeGainAt(FadeShape::linear, 48.0 - d, 48.0),
                                          1.0f, 1.0e-6f);
            }
        }

        beginTest("applyFade ramps only the given region of every channel");
        {
            juce::AudioBuffer<float> buffer(2, 20);
            for (int channel = 0; channel < 2; ++channel)
                juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), 1.0f, 20);

            applyFade(buffer, 5, 11, FadeDirection::in, FadeShape::linear);
            for (int channel = 0; channel < 2; ++channel)
            {
                expectWithinAbsoluteError(buffer.getSample(channel, 4), 1.0f, 0.0f);
                expectWithinAbsoluteError(buffer.getSample(channel, 5), 0.0f, 0.0f);
                expectWithinAbsoluteError(buffer.getSample(channel, 10), 0.5f, 1.0e-6f);
                expectWithinAbsoluteError(buffer.getSample(channel, 15), 1.0f, 0.0f);
                expectWithinAbsoluteError(buffer.getSample(channel, 16), 1.0f, 0.0f);
            }

            applyFade(buffer, 0, 20, FadeDirection::out, FadeShape::equalPower);
            expectWithinAbsoluteError(buffer.getSample(0, 0), 1.0f, 1.0e-7f);
            expectWithinAbsoluteError(buffer.getSample(1, 19), 0.0f, 1.0e-7f);
        }

        beginTest("applyFade on empty and single-sample regions");
        {
            juce::AudioBuffer<float> buffer(1, 4);
            juce::FloatVectorOperations::fill(buffer.getWritePointer(0), 1.0f, 4);
            applyFade(buffer, 2, 0, FadeDirection::in, FadeShape::linear);
            applyFade(buffer, 3, 1, FadeDirection::in, FadeShape::linear);
            for (int i = 0; i < 4; ++i)
                expectWithinAbsoluteError(buffer.getSample(0, i), 1.0f, 0.0f);
        }
    }
};

static FadeTests fadeTests;

} // namespace gedit::dsp
