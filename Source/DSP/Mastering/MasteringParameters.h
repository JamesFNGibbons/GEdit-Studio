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

#pragma once

#include "DSP/Framework/Parameter.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>

namespace gedit::dsp::mastering
{

/** Parameter ranges and display formats shared by the mastering effects, so every control reads the same way in the
    generic UI. Each function builds a fresh ParameterOptions (it allocates): message thread, in an effect's
    constructor. The read helpers at the bottom are real-time safe. */

/** A range from `minimum` to `maximum` whose midpoint sits at `centre` (for frequencies, times and ratios). */
inline juce::NormalisableRange<float> skewedRange(float minimum, float maximum, float centre)
{
    juce::NormalisableRange<float> range(minimum, maximum);
    range.setSkewForCentre(centre);
    return range;
}

/** A range of whole numbers 0 .. count - 1, for choices and switches. */
inline juce::NormalisableRange<float> choiceRange(int count)
{
    return juce::NormalisableRange<float>(0.0f, static_cast<float>(std::max(1, count - 1)), 1.0f);
}

/** Decibels with one decimal ("-6.0 dB"), smoothed linearly. */
inline ParameterOptions decibelOptions(double rampSeconds = 0.05)
{
    ParameterOptions options;
    options.unit = "dB";
    options.rampSeconds = rampSeconds;
    options.valueToText = [](float db) { return juce::String(db, 1) + " dB"; };
    return options;
}

/** Formats a frequency: "120 Hz", "2.50 kHz". */
inline juce::String frequencyToText(float hz)
{
    if (hz >= 1000.0f)
        return juce::String(hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";
    return (hz < 100.0f ? juce::String(hz, 1) : juce::String(juce::roundToInt(hz))) + " Hz";
}

/** Parses "2.5k", "2.5 kHz" or "120" into Hz. */
inline float textToFrequency(const juce::String& text)
{
    const auto trimmed = text.trim().toLowerCase();
    const auto value = trimmed.getFloatValue();
    return trimmed.containsChar('k') ? value * 1000.0f : value;
}

/** Frequencies in Hz, smoothed multiplicatively (the range must stay above zero). */
inline ParameterOptions frequencyOptions(double rampSeconds = 0.05)
{
    ParameterOptions options;
    options.unit = "Hz";
    options.rampSeconds = rampSeconds;
    options.smoothing = ParameterSmoothing::multiplicative;
    options.valueToText = [](float hz) { return frequencyToText(hz); };
    options.textToValue = [](const juce::String& text) { return textToFrequency(text); };
    return options;
}

/** Frequencies in Hz where anything below `offBelow` means "Off" (e.g. a bass-mono or side-chain filter). Not
    smoothed: the effect ramps the filter in and out itself. */
inline ParameterOptions switchableFrequencyOptions(float offBelow)
{
    ParameterOptions options;
    options.unit = "Hz";
    options.rampSeconds = 0.0;
    options.valueToText = [offBelow](float hz) { return hz < offBelow ? juce::String("Off") : frequencyToText(hz); };
    options.textToValue = [](const juce::String& text)
    { return text.trim().equalsIgnoreCase("off") ? 0.0f : textToFrequency(text); };
    return options;
}

/** Times in milliseconds ("0.50 ms", "12.5 ms", "250 ms"). Not smoothed: time constants are read once per block. */
inline ParameterOptions millisecondOptions()
{
    ParameterOptions options;
    options.unit = "ms";
    options.rampSeconds = 0.0;
    options.valueToText = [](float ms)
    {
        const auto decimals = ms < 10.0f ? 2 : (ms < 100.0f ? 1 : 0);
        return juce::String(ms, decimals) + " ms";
    };
    return options;
}

/** Percentages ("75%"), smoothed linearly. */
inline ParameterOptions percentOptions(double rampSeconds = 0.05)
{
    ParameterOptions options;
    options.unit = "%";
    options.rampSeconds = rampSeconds;
    options.valueToText = [](float percent) { return juce::String(juce::roundToInt(percent)) + "%"; };
    return options;
}

/** Compression ratios ("4.0:1"), smoothed linearly. */
inline ParameterOptions ratioOptions()
{
    ParameterOptions options;
    options.unit = ":1";
    options.valueToText = [](float ratio) { return juce::String(ratio, ratio < 10.0f ? 1 : 0) + ":1"; };
    return options;
}

/** A choice between named options (stored as the index 0 .. names.size() - 1). Not smoothed. Text matches a name
    case-insensitively, or falls back to the number. */
inline ParameterOptions choiceOptions(const juce::StringArray& names)
{
    ParameterOptions options;
    options.rampSeconds = 0.0;
    options.valueToText = [names](float value)
    { return names[std::clamp(juce::roundToInt(value), 0, std::max(0, names.size() - 1))]; };
    options.textToValue = [names](const juce::String& text)
    {
        const auto index = names.indexOf(text.trim(), true);
        return static_cast<float>(index >= 0 ? index : text.getIntValue());
    };
    return options;
}

/** An on/off switch (0 = off, 1 = on). */
inline ParameterOptions switchOptions() { return choiceOptions({"Off", "On"}); }

//======================================================================================================================
/** The chosen index of a choice parameter (its target, not smoothed). Real-time safe. Any thread. */
[[nodiscard]] inline int choiceIndex(const Parameter& parameter) noexcept
{
    return juce::roundToInt(parameter.getValue());
}

/** True if a switch parameter is on. Real-time safe. Any thread. */
[[nodiscard]] inline bool isOn(const Parameter& parameter) noexcept { return parameter.getValue() > 0.5f; }

} // namespace gedit::dsp::mastering
