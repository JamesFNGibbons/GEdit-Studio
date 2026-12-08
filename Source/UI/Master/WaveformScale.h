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

#include <juce_graphics/juce_graphics.h>

#include <array>
#include <cmath>
#include <limits>

namespace gedit::ui
{

/** The Master tab waveform's amplitude scale. It is CALIBRATED: fixed, never fitted to the audio, so
    the picture is proof of the samples. A quiet track is drawn small, and gain or a limiter makes it
    grow exactly as the samples do. The Original, the Mastered and the overlay always share it.

    - The full half-height is +1 dBFS (headroomDb), a little headroom above 0 dBFS, so 0 dBFS is always
      the same pixel and float samples over 0 dBFS (possible before a limiter) have room to show.
      Anything beyond +1 dBFS is clipped at the edge.
    - Linear: y = sample x (half-height / 10^(1/20)), measured from the centre line.
    - Decibels: a fixed range from +1 dBFS at the edge down to floorDb (-48 dBFS) at the centre.

    Pure functions, kept free of components so they can be unit tested. Any thread. */
struct WaveformScale
{
    enum class Mode
    {
        linear,
        decibels
    };

    static constexpr float headroomDb = 1.0f; ///< the edge of the waveform, in dBFS
    static constexpr float floorDb = -48.0f;  ///< the centre line in decibel mode, in dBFS

    /** The linear gain at the edge: 10^(1/20). */
    static float getTopGain() noexcept { return std::pow(10.0f, headroomDb / 20.0f); }

    /** Where a sample magnitude sits, from 0 (the centre) to 1 (the edge, +1 dBFS); anything beyond
        the edge is clipped to 1. */
    static float proportionFor(float magnitude, Mode mode) noexcept
    {
        magnitude = std::abs(magnitude);
        float proportion = 0.0f;
        if (mode == Mode::decibels)
        {
            if (magnitude <= 0.0f)
                return 0.0f;
            const auto db = 20.0f * std::log10(magnitude);
            proportion = (db - floorDb) / (headroomDb - floorDb);
        }
        else
            proportion = magnitude / getTopGain();
        return juce::jlimit(0.0f, 1.0f, proportion);
    }

    /** The y of a sample `value` (1 = 0 dBFS) in `area`: positive values above the centre line,
        negative ones below, the top and bottom edges of `area` at +1 dBFS. */
    static float yForSample(float value, juce::Rectangle<float> area, Mode mode) noexcept
    {
        const auto centre = area.getCentreY();
        const auto offset = proportionFor(value, mode) * area.getHeight() * 0.5f;
        return value >= 0.0f ? centre - offset : centre + offset;
    }

    /** The level in dBFS that `y` shows in `area`, in either half: -inf at the centre, +1 dBFS at the
        edges (and clipped there). */
    static float dbForY(float y, juce::Rectangle<float> area, Mode mode) noexcept
    {
        constexpr auto minusInfinity = -std::numeric_limits<float>::infinity();
        const auto half = area.getHeight() * 0.5f;
        if (half <= 0.0f)
            return minusInfinity;
        const auto proportion = juce::jlimit(0.0f, 1.0f, std::abs(area.getCentreY() - y) / half);
        if (proportion <= 0.0f)
            return minusInfinity;
        if (mode == Mode::decibels)
            return floorDb + proportion * (headroomDb - floorDb);
        return 20.0f * std::log10(proportion * getTopGain());
    }

    /** The linear gain of a dBFS level (-inf gives 0). */
    static float gainFor(float db) noexcept { return std::isfinite(db) ? std::pow(10.0f, db / 20.0f) : 0.0f; }

    /** True for a sample over 0 dBFS. */
    static bool isOver(float value) noexcept { return std::abs(value) > 1.0f; }

    /** The ruler's labelled levels in linear mode, in dBFS (the centre line, -inf, is drawn apart). */
    static constexpr std::array<float, 6> linearTicksDb{0.0f, -1.0f, -3.0f, -6.0f, -12.0f, -24.0f};
    /** The ruler's step in decibel mode: 0, -6, -12 ... down to the floor (the centre line, -inf). */
    static constexpr float decibelTickStepDb = 6.0f;
};

} // namespace gedit::ui
