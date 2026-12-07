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

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>

namespace gedit::dsp
{

/** How a Parameter ramps between values on the audio thread. */
enum class ParameterSmoothing
{
    /** Equal steps in the parameter's own unit. Use for dB, pan, mix and most other values. */
    linear,

    /** Equal ratios per sample (exponential in the parameter's unit). Use for strictly positive values heard on a
        log scale, such as frequencies or linear gains. The range must not include or cross zero. */
    multiplicative
};

/** Optional settings for a Parameter. Anything left empty gets a sensible default. */
struct ParameterOptions
{
    /** Unit label shown after the value, e.g. "dB", "Hz", "%". Empty for unitless values. */
    juce::String unit{};

    /** Ramp time of the audio-thread smoother. 0 jumps straight to new values. */
    double rampSeconds = 0.05;

    /** Smoothing curve; see ParameterSmoothing. */
    ParameterSmoothing smoothing = ParameterSmoothing::linear;

    /** Formats a plain value for display. Defaults to the number plus the unit label ("-6.0 dB"; "-inf dB" at or below
        dsp::minusInfinityDb for dB values). */
    std::function<juce::String(float)> valueToText{};

    /** Parses user text into a plain value (the result is clamped by the Parameter). Defaults to reading the leading
        number, with "-inf" mapping to the bottom of the range. */
    std::function<float(const juce::String&)> textToValue{};
};

/** One adjustable value of an effect: a range, a default, a unit and text conversion, plus an atomic target that any
    thread may set and a smoother the audio thread reads one sample at a time.

    Owned by a ParameterSet (and so by an Effect). Value accessors (setValue/getValue and the normalised and text
    variants) are safe from any thread. The smoother (prepare, reset, updateTarget, getNextValue, skip, isSmoothing,
    getCurrentValue) belongs to the audio thread: it is real-time safe, but only one thread may drive it at a time, and
    prepare/reset only happen while the effect is not processing. */
class Parameter
{
public:
    /** Creates a parameter. `defaultValue` is clamped into `range` and becomes the initial value. Message thread. */
    Parameter(juce::String parameterId, juce::String parameterName, juce::NormalisableRange<float> valueRange,
              float defaultValue, ParameterOptions options = {});

    //==================================================================================================================
    /** Stable identifier used in saved state, e.g. "gain". Any thread. */
    const juce::String& getId() const noexcept { return id; }

    /** Name shown to the user, e.g. "Gain". Any thread. */
    const juce::String& getName() const noexcept { return name; }

    /** Unit label, e.g. "dB" (may be empty). Any thread. */
    const juce::String& getUnit() const noexcept { return unit; }

    /** The range of plain values, including its skew and step interval. Any thread. */
    const juce::NormalisableRange<float>& getRange() const noexcept { return range; }

    /** The value a new parameter starts with and resetToDefault() restores. Any thread. */
    float getDefaultValue() const noexcept { return defaultValue; }

    /** Ramp time of the audio-thread smoother in seconds. Any thread. */
    double getRampSeconds() const noexcept { return rampSeconds; }

    /** Smoothing curve used on the audio thread. Any thread. */
    ParameterSmoothing getSmoothing() const noexcept { return smoothing; }

    //==================================================================================================================
    /** Sets the target value in plain units; it is clamped and snapped to the range. The audio thread ramps to it.
        Lock-free. Any thread. */
    void setValue(float newValue) noexcept;

    /** The current target value in plain units (not the smoothed value the audio thread is at). Lock-free. Any thread. */
    float getValue() const noexcept { return target.load(std::memory_order_relaxed); }

    /** Sets the target from a normalised position in [0, 1] (clamped), for generic UIs and automation. Any thread. */
    void setNormalisedValue(float normalised) noexcept;

    /** The target as a normalised position in [0, 1]. Any thread. */
    float getNormalisedValue() const noexcept;

    /** Sets the target back to the default value. Any thread. */
    void resetToDefault() noexcept { setValue(defaultValue); }

    //==================================================================================================================
    /** Formats a plain value with the parameter's valueToText function. Allocates. Message thread (or any non-audio
        thread). */
    juce::String toText(float value) const;

    /** Parses text into a clamped plain value without changing the parameter. Message thread (or any non-audio
        thread). */
    float fromText(const juce::String& text) const;

    /** The current target formatted for display. Message thread (or any non-audio thread). */
    juce::String getText() const { return toText(getValue()); }

    /** Parses text and sets the target from it. Message thread (or any non-audio thread). */
    void setText(const juce::String& text) { setValue(fromText(text)); }

    //==================================================================================================================
    /** Sets the smoother's sample rate and jumps it to the current target with no ramp. Called by Effect::prepare.
        Real-time safe, but only while the owning effect is not processing. */
    void prepare(double sampleRate) noexcept;

    /** Jumps the smoother to the current target with no ramp. Called by Effect::reset. Real-time safe, but only while
        the owning effect is not processing (or from the audio thread itself). */
    void reset() noexcept;

    /** Picks up the latest target set from another thread and starts a ramp towards it if it changed.
        getNextValue() and skip() call this themselves; call it at the start of a block before isSmoothing() to decide
        whether the block can use a constant value. Real-time safe. Audio thread. */
    void updateTarget() noexcept;

    /** Picks up the latest target and returns the next smoothed sample value. Real-time safe. Audio thread. */
    float getNextValue() noexcept;

    /** Picks up the latest target and advances the smoother by `numSamples`, as if getNextValue() had been called that
        many times. Returns the new current value. Real-time safe. Audio thread. */
    float skip(int numSamples) noexcept;

    /** True while the smoother is ramping towards its target. Real-time safe. Audio thread. */
    bool isSmoothing() const noexcept;

    /** The smoother's current value (the last value returned by getNextValue()). Real-time safe. Audio thread. */
    float getCurrentValue() const noexcept;

private:
    float clampToRange(float value) const noexcept;

    const juce::String id, name, unit;
    const juce::NormalisableRange<float> range;
    const float defaultValue;
    const double rampSeconds;
    const ParameterSmoothing smoothing;
    const std::function<juce::String(float)> valueToText;
    const std::function<float(const juce::String&)> textToValue;

    std::atomic<float> target;
    static_assert(std::atomic<float>::is_always_lock_free);

    // Only the smoother matching `smoothing` is used. JUCE fixes the curve at compile time, so both are kept rather
    // than allocating one behind a pointer.
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> linearSmoother;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> multiplicativeSmoother;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Parameter)
};

} // namespace gedit::dsp
