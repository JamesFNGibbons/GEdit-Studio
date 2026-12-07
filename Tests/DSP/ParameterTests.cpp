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

#include "DSP/Framework/Parameter.h"

#include <limits>

namespace gedit::dsp
{

class ParameterTests : public juce::UnitTest
{
public:
    ParameterTests() : juce::UnitTest("Parameter", "GEdit") {}

    void runTest() override
    {
        beginTest("Values are clamped and snapped to the range");
        {
            Parameter parameter("level", "Level", {0.0f, 10.0f}, 20.0f);
            expectWithinAbsoluteError(parameter.getDefaultValue(), 10.0f, 0.0f);
            parameter.setValue(-5.0f);
            expectWithinAbsoluteError(parameter.getValue(), 0.0f, 0.0f);
            parameter.setValue(11.0f);
            expectWithinAbsoluteError(parameter.getValue(), 10.0f, 0.0f);
            parameter.setValue(std::numeric_limits<float>::quiet_NaN());
            expectWithinAbsoluteError(parameter.getValue(), 0.0f, 0.0f);
            parameter.setValue(std::numeric_limits<float>::infinity());
            expectWithinAbsoluteError(parameter.getValue(), 10.0f, 0.0f);

            Parameter stepped("steps", "Steps", {0.0f, 10.0f, 1.0f}, 3.4f);
            expectWithinAbsoluteError(stepped.getValue(), 3.0f, 0.0f);
            stepped.setValue(7.6f);
            expectWithinAbsoluteError(stepped.getValue(), 8.0f, 0.0f);
            stepped.resetToDefault();
            expectWithinAbsoluteError(stepped.getValue(), 3.0f, 0.0f);
        }

        beginTest("Normalised values round-trip, including skewed ranges");
        {
            juce::NormalisableRange<float> range(20.0f, 20000.0f);
            range.setSkewForCentre(1000.0f);
            Parameter frequency("frequency", "Frequency", range, 1000.0f, {.unit = "Hz"});
            expectWithinAbsoluteError(frequency.getNormalisedValue(), 0.5f, 1.0e-5f);

            for (const auto normalised : {0.0f, 0.1f, 0.37f, 0.8f, 1.0f})
            {
                frequency.setNormalisedValue(normalised);
                expectWithinAbsoluteError(frequency.getNormalisedValue(), normalised, 1.0e-5f);
            }

            frequency.setNormalisedValue(1.5f);
            expectWithinAbsoluteError(frequency.getValue(), 20000.0f, 0.0f);
        }

        beginTest("Linear smoothing reaches the target in the ramp time, monotonically");
        {
            Parameter parameter("mix", "Mix", {0.0f, 1.0f}, 0.0f, {.rampSeconds = 0.01});
            parameter.prepare(1000.0); // 10-sample ramp
            expect(!parameter.isSmoothing());
            expectWithinAbsoluteError(parameter.getNextValue(), 0.0f, 0.0f);

            parameter.setValue(1.0f);
            auto previous = parameter.getCurrentValue();
            for (int i = 0; i < 9; ++i)
            {
                const auto value = parameter.getNextValue();
                expect(value > previous, "ramp must rise every sample");
                expect(value < 1.0f, "ramp must not arrive early");
                previous = value;
            }
            expect(parameter.isSmoothing());
            expectWithinAbsoluteError(parameter.getNextValue(), 1.0f, 0.0f);
            expect(!parameter.isSmoothing());

            parameter.setValue(0.0f);
            expectWithinAbsoluteError(parameter.skip(5), 0.5f, 1.0e-6f);
            expectWithinAbsoluteError(parameter.skip(5), 0.0f, 0.0f);
        }

        beginTest("Multiplicative smoothing reaches the target, monotonically");
        {
            Parameter parameter("frequency", "Frequency", {20.0f, 20000.0f}, 100.0f,
                                {.unit = "Hz", .rampSeconds = 0.02, .smoothing = ParameterSmoothing::multiplicative});
            parameter.prepare(1000.0); // 20-sample ramp
            parameter.setValue(10000.0f);

            auto previous = parameter.getCurrentValue();
            for (int i = 0; i < 19; ++i)
            {
                const auto value = parameter.getNextValue();
                expect(value > previous && value < 10000.0f);
                previous = value;
            }
            expectWithinAbsoluteError(parameter.getNextValue(), 10000.0f, 0.0f);

            // Equal ratios: halfway in time is the geometric mean.
            parameter.setValue(100.0f);
            expectWithinAbsoluteError(parameter.skip(10), 1000.0f, 0.5f);
        }

        beginTest("prepare and reset jump straight to the target");
        {
            Parameter parameter("mix", "Mix", {0.0f, 1.0f}, 0.0f);
            parameter.setValue(0.75f);
            parameter.prepare(48000.0);
            expect(!parameter.isSmoothing());
            expectWithinAbsoluteError(parameter.getCurrentValue(), 0.75f, 0.0f);

            parameter.setValue(0.25f);
            parameter.updateTarget();
            expect(parameter.isSmoothing());
            parameter.reset();
            expect(!parameter.isSmoothing());
            expectWithinAbsoluteError(parameter.getNextValue(), 0.25f, 0.0f);
        }

        beginTest("Text conversion");
        {
            Parameter gain("gain", "Gain", {-100.0f, 12.0f}, -6.0f, {.unit = "dB"});
            expectEquals(gain.getText(), juce::String("-6.0 dB"));
            expectEquals(gain.toText(-100.0f), juce::String("-inf dB"));
            expectWithinAbsoluteError(gain.fromText(" -12.5 dB"), -12.5f, 1.0e-6f);
            expectWithinAbsoluteError(gain.fromText("-inf"), -100.0f, 0.0f);
            expectWithinAbsoluteError(gain.fromText("99"), 12.0f, 0.0f);
            gain.setText("3 dB");
            expectWithinAbsoluteError(gain.getValue(), 3.0f, 0.0f);

            Parameter steps("steps", "Steps", {0.0f, 16.0f, 1.0f}, 4.0f);
            expectEquals(steps.getText(), juce::String("4"));

            Parameter mix("mix", "Mix", {0.0f, 100.0f}, 50.0f, {.unit = "%"});
            expectEquals(mix.getText(), juce::String("50.00 %"));

            Parameter custom(
                "custom", "Custom", {0.0f, 1.0f}, 1.0f,
                {.valueToText = [](float v) { return v > 0.5f ? juce::String("On") : juce::String("Off"); },
                 .textToValue = [](const juce::String& t) { return t == "On" ? 1.0f : 0.0f; }});
            expectEquals(custom.getText(), juce::String("On"));
            custom.setText("Off");
            expectEquals(custom.getText(), juce::String("Off"));
        }
    }
};

static ParameterTests parameterTests;

} // namespace gedit::dsp
