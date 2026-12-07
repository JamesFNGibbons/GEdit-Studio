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
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gedit::dsp
{

/** Shape of a fade curve. Linear fades are the simplest; equal-power fades keep the summed power of a crossfade
    constant, which avoids the level dip a linear crossfade has between uncorrelated material. */
enum class FadeShape
{
    linear,
    equalPower
};

/** Whether a fade ramps the level up (silence → full) or down (full → silence). */
enum class FadeDirection
{
    in,
    out
};

/** Fade-in gain of a linear fade at position `t` in [0, 1] (clamped): 0 at the start, 1 at the end.
    Stateless and real-time safe. Any thread. */
[[nodiscard]] constexpr float linearFadeGain(float t) noexcept { return std::clamp(t, 0.0f, 1.0f); }

/** Fade-in gain of an equal-power (quarter-sine) fade at position `t` in [0, 1] (clamped): 0 at the start, 1 at the
    end. A fade-in at t and a fade-out at t have squared gains that sum to 1. Real-time safe. Any thread. */
[[nodiscard]] inline float equalPowerFadeGain(float t) noexcept
{
    return std::sin(std::clamp(t, 0.0f, 1.0f) * std::numbers::pi_v<float> * 0.5f);
}

/** Gain of a fade of the given shape and direction at position `t` in [0, 1] (clamped). A fade-out mirrors the
    fade-in: it is 1 at t = 0 and 0 at t = 1. Real-time safe. Any thread. */
[[nodiscard]] inline float fadeGain(FadeShape shape, FadeDirection direction, float t) noexcept
{
    const auto position = direction == FadeDirection::in ? t : 1.0f - t;
    return shape == FadeShape::linear ? linearFadeGain(position) : equalPowerFadeGain(position);
}

/** Gain `distance` into a fade-in `length` long (any unit: samples or seconds), with the given shape: 0 at the
    fade's start, 1 at and after its end. A fade-out uses the distance *to its end*, which mirrors it exactly, so a
    fade-in and a fade-out over the same stretch make a matched crossfade. A non-positive length means no fade
    (gain 1). Real-time safe. Any thread. */
[[nodiscard]] inline float fadeGainAt(FadeShape shape, double distance, double length) noexcept
{
    if (length <= 0.0 || distance >= length)
        return 1.0f;
    const auto t = static_cast<float>(distance / length);
    return shape == FadeShape::linear ? linearFadeGain(t) : equalPowerFadeGain(t);
}

/** Applies a complete fade across every sample of `block`, on all channels. The first sample gets the gain at t = 0
    and the last sample the gain at t = 1, so a fade-in starts from silence and ends at full level. A single-sample
    block gets the end gain. Real-time safe (no allocation). Any thread that owns the block. */
inline void applyFade(juce::dsp::AudioBlock<float> block, FadeDirection direction, FadeShape shape) noexcept
{
    const auto numSamples = block.getNumSamples();
    if (numSamples == 0)
        return;

    const auto lastIndex = static_cast<float>(numSamples - 1);
    for (size_t i = 0; i < numSamples; ++i)
    {
        const auto t = numSamples > 1 ? static_cast<float>(i) / lastIndex : 1.0f;
        const auto gain = fadeGain(shape, direction, t);
        for (size_t channel = 0; channel < block.getNumChannels(); ++channel)
            block.getChannelPointer(channel)[i] *= gain;
    }
}

/** Applies a complete fade to `numSamples` samples of `buffer` starting at `startSample`, on all channels. The region
    must lie inside the buffer. Real-time safe. Any thread that owns the buffer. */
inline void applyFade(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, FadeDirection direction,
                      FadeShape shape) noexcept
{
    jassert(startSample >= 0 && numSamples >= 0 && startSample + numSamples <= buffer.getNumSamples());
    applyFade(juce::dsp::AudioBlock<float>(buffer).getSubBlock(static_cast<size_t>(startSample),
                                                               static_cast<size_t>(numSamples)),
              direction, shape);
}

} // namespace gedit::dsp
