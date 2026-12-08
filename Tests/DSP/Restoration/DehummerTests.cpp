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

#include "DSP/Restoration/Dehummer.h"

#include "DSP/Restoration/Restoration.h"
#include "DSP/Restoration/RestorationMath.h"
#include "RestorationTestSignals.h"

#include <cmath>

namespace gedit::dsp
{

class DehummerTests : public juce::UnitTest
{
public:
    DehummerTests() : juce::UnitTest("Dehummer", "GEdit") {}

    void runTest() override
    {
        using namespace restorationtests;

        for (const auto mains : {50.0, 60.0})
        {
            beginTest("Removes " + juce::String(juce::roundToInt(mains)) +
                      " Hz hum and 3 harmonics by 25 dB and leaves a 1 kHz tone within 0.2 dB");

            const int length = static_cast<int>(10.0 * testRate);
            juce::AudioBuffer<float> input(1, length);
            input.clear();
            addSine(input, 1000.0, 0.5);
            const auto humAmplitude = restoration::decibelsToGain(-30.0);
            for (int k = 1; k <= 4; ++k)
                addSine(input, mains * k, humAmplitude, 0.7 * k);

            RestorationSettings settings;
            settings.dehum.enabled = true;
            settings.dehum.strength = 0.7f;
            juce::AudioBuffer<float> output;
            RestorationProcessor::Stats stats;
            expect(render(settings, input, output, 65536, false, &stats).wasOk());
            expectWithinAbsoluteError(static_cast<double>(stats.humFrequency), mains, 0.1);

            // Measure after the filters have faded in.
            const int start = static_cast<int>(4.0 * testRate);
            const int span = static_cast<int>(5.0 * testRate);
            const auto* in = input.getReadPointer(0, start);
            const auto* out = output.getReadPointer(0, start);
            for (int k = 1; k <= 4; ++k)
            {
                const auto before = restoration::measureToneAmplitude(in, span, mains * k, testRate);
                const auto after = restoration::measureToneAmplitude(out, span, mains * k, testRate);
                const auto removed = 20.0 * std::log10(before / std::max(after, 1.0e-12));
                logMessage("Harmonic " + juce::String(k) + ": " + juce::String(removed, 1) + " dB removed");
                expectGreaterOrEqual(removed, 25.0);
            }

            const auto toneBefore = restoration::measureToneAmplitude(in, span, 1000.0, testRate);
            const auto toneAfter = restoration::measureToneAmplitude(out, span, 1000.0, testRate);
            expectWithinAbsoluteError(20.0 * std::log10(toneAfter / toneBefore), 0.0, 0.2);
        }

        beginTest("Silence in, silence out; no hum, nothing removed");
        {
            const int length = static_cast<int>(4.0 * testRate);
            juce::AudioBuffer<float> silent(1, length);
            silent.clear();
            RestorationSettings settings;
            settings.dehum.enabled = true;
            juce::AudioBuffer<float> output;
            expect(render(settings, silent, output).wasOk());
            expectLessOrEqual(output.getMagnitude(0, 0, length), 0.0f);

            const auto music = makeMusicLike(1, length, 0.001, 5);
            expect(render(settings, music, output).wasOk());
            const auto signal = energyOf(music, 0, 0, length);
            expectGreaterThan(toDb(signal / std::max(1.0e-20, errorEnergy(music, output, 0, 0, length))), 40.0);
        }
    }
};

static DehummerTests dehummerTests;

} // namespace gedit::dsp
