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

#include "DSP/Primitives/Gain.h"

namespace gedit::dsp
{

namespace
{
std::function<juce::String(float)> makeDefaultValueToText(const juce::String& unit,
                                                          const juce::NormalisableRange<float>& range)
{
    if (unit == "dB")
        return [](float value)
        { return value <= minusInfinityDb ? juce::String("-inf dB") : juce::String(value, 1) + " dB"; };

    // Whole-number steps print without decimals; continuous values get two.
    const auto decimals = range.interval >= 1.0f ? 0 : 2;
    const auto suffix = unit.isEmpty() ? juce::String() : " " + unit;
    return [decimals, suffix](float value) { return juce::String(value, decimals) + suffix; };
}

std::function<float(const juce::String&)> makeDefaultTextToValue(const juce::NormalisableRange<float>& range)
{
    const auto bottom = range.start;
    return [bottom](const juce::String& text)
    {
        const auto trimmed = text.trim();
        if (trimmed.startsWithIgnoreCase("-inf"))
            return bottom;
        return trimmed.getFloatValue();
    };
}
} // namespace

Parameter::Parameter(juce::String parameterId, juce::String parameterName, juce::NormalisableRange<float> valueRange,
                     float defaultValueToUse, ParameterOptions options)
    : id(std::move(parameterId)),
      name(std::move(parameterName)),
      unit(options.unit),
      range(valueRange),
      defaultValue(range.snapToLegalValue(defaultValueToUse)),
      rampSeconds(juce::jmax(0.0, options.rampSeconds)),
      smoothing(options.smoothing),
      valueToText(options.valueToText ? std::move(options.valueToText) : makeDefaultValueToText(unit, range)),
      textToValue(options.textToValue ? std::move(options.textToValue) : makeDefaultTextToValue(range)),
      target(defaultValue),
      linearSmoother(defaultValue),
      multiplicativeSmoother(1.0f)
{
    jassert(id.isNotEmpty());

    // Multiplicative ramps can't reach or cross zero.
    jassert(smoothing == ParameterSmoothing::linear || range.start > 0.0f || range.end < 0.0f);

    if (smoothing == ParameterSmoothing::multiplicative)
        multiplicativeSmoother.setCurrentAndTargetValue(defaultValue);
}

float Parameter::clampToRange(float value) const noexcept
{
    // snapToLegalValue clamps to the range and applies the step interval / custom snapping.
    return range.snapToLegalValue(std::isfinite(value) ? value : (value > 0.0f ? range.end : range.start));
}

void Parameter::setValue(float newValue) noexcept { target.store(clampToRange(newValue), std::memory_order_relaxed); }

void Parameter::setNormalisedValue(float normalised) noexcept
{
    setValue(range.convertFrom0to1(juce::jlimit(0.0f, 1.0f, normalised)));
}

float Parameter::getNormalisedValue() const noexcept { return range.convertTo0to1(getValue()); }

juce::String Parameter::toText(float value) const { return valueToText(value); }

float Parameter::fromText(const juce::String& text) const { return clampToRange(textToValue(text)); }

void Parameter::prepare(double sampleRate) noexcept
{
    jassert(sampleRate > 0.0);
    linearSmoother.reset(sampleRate, rampSeconds);
    multiplicativeSmoother.reset(sampleRate, rampSeconds);
    reset();
}

void Parameter::reset() noexcept
{
    const auto value = getValue();
    if (smoothing == ParameterSmoothing::linear)
        linearSmoother.setCurrentAndTargetValue(value);
    else
        multiplicativeSmoother.setCurrentAndTargetValue(value);
}

void Parameter::updateTarget() noexcept
{
    // SmoothedValue::setTargetValue ignores values equal to its current target, so calling this every sample only
    // starts a new ramp when the value really changed.
    const auto value = getValue();
    if (smoothing == ParameterSmoothing::linear)
        linearSmoother.setTargetValue(value);
    else
        multiplicativeSmoother.setTargetValue(value);
}

float Parameter::getNextValue() noexcept
{
    updateTarget();
    return smoothing == ParameterSmoothing::linear ? linearSmoother.getNextValue()
                                                   : multiplicativeSmoother.getNextValue();
}

float Parameter::skip(int numSamples) noexcept
{
    updateTarget();
    return smoothing == ParameterSmoothing::linear ? linearSmoother.skip(numSamples)
                                                   : multiplicativeSmoother.skip(numSamples);
}

bool Parameter::isSmoothing() const noexcept
{
    return smoothing == ParameterSmoothing::linear ? linearSmoother.isSmoothing()
                                                   : multiplicativeSmoother.isSmoothing();
}

float Parameter::getCurrentValue() const noexcept
{
    return smoothing == ParameterSmoothing::linear ? linearSmoother.getCurrentValue()
                                                   : multiplicativeSmoother.getCurrentValue();
}

} // namespace gedit::dsp
