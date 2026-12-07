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

#include "Model/Track.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>
#include <limits>

namespace gedit::ui
{

/** The maths behind the mixer's faders, dB scales and meters, kept free of components so it can
    be unit tested.

    One law maps dB to a 0..1 position for both the volume fader and the meter beside it, so a
    scale mark reads the same on both: the fader's skewed range from model::TrackMix::minVolumeDb
    (shown as -inf) to maxVolumeDb (+6 dB) with -15 dB half-way up. The fader is styled with
    faderRange() itself, so the marks sit exactly where the fader puts those values.

    Levels are linear sample-peak gains (1 = 0 dBFS), as the audio engine reports them.

    Header-only and stateless apart from PeakHold. Any thread. */
class MeterScale
{
public:
    static constexpr double minDb = static_cast<double>(model::TrackMix::minVolumeDb); ///< bottom, shown as -inf
    static constexpr double maxDb = static_cast<double>(model::TrackMix::maxVolumeDb); ///< top, +6 dB
    static constexpr double midDb = -15.0;   ///< the value half-way up the fader
    static constexpr double faderStep = 0.1; ///< fader resolution in dB

    /** Where the meter colour turns from green to yellow, and from yellow to red. */
    static constexpr double yellowDb = -12.0;
    static constexpr double redDb = -3.0;

    /** The fader's range and skew. ChannelStrip::styleFader applies exactly this to its sliders. */
    static juce::NormalisableRange<double> faderRange()
    {
        juce::NormalisableRange<double> range(minDb, maxDb, faderStep);
        range.setSkewForCentre(midDb);
        return range;
    }

    /** The skew factor juce::NormalisableRange::setSkewForCentre(midDb) gives faderRange(). */
    static double skew() noexcept { return std::log(0.5) / std::log((midDb - minDb) / (maxDb - minDb)); }

    /** 0..1 position of a dB value on the fader and meter (0 = bottom, 1 = top). Values at or below
        minDb (including -inf) give 0; values above maxDb give 1. */
    static double toProportion(double db) noexcept
    {
        if (!(db > minDb)) // also catches -inf and NaN
            return 0.0;
        if (db >= maxDb)
            return 1.0;
        // NormalisableRange::convertTo0to1 for faderRange(), written out so it needs no range object.
        return std::pow((db - minDb) / (maxDb - minDb), skew());
    }

    /** Linear gain to dB; 0 (or less) gives -inf. */
    static double gainToDb(float gain) noexcept
    {
        return gain > 0.0f ? 20.0 * std::log10(static_cast<double>(gain)) : -std::numeric_limits<double>::infinity();
    }

    /** A sample over full scale: strictly above 0 dBFS. */
    static bool isClip(float gain) noexcept { return gain > 1.0f; }

    /** The peak readout's text: one decimal, "+" above 0 dB, "-inf" for silence (anything that
        would round to -100 dB or below). */
    static juce::String formatPeak(double db)
    {
        if (!(db > -99.95))
            return "-inf";
        const auto rounded = std::round(db * 10.0) / 10.0;
        if (std::abs(rounded) < 0.05)
            return "0.0";
        return (rounded > 0.0 ? "+" : "") + juce::String(rounded, 1);
    }

    // --- scale marks ----------------------------------------------------------------------------

    /** The marks on the scale, from the top. The last one (-inf) sits at the bottom, minDb. */
    static constexpr std::array<double, 10> markDbs{
        6.0, 0.0, -6.0, -12.0, -18.0, -24.0, -36.0, -48.0, -60.0, -std::numeric_limits<double>::infinity()};

    /** The order marks are kept in when there isn't room for all of them (indices into markDbs):
        0 dB first, then the two ends, then the marks that best split the gaps. */
    static constexpr std::array<size_t, 10> priority{1, 9, 0, 3, 5, 2, 4, 6, 7, 8};

    /** "+6", "0", "-12", "-inf". */
    static juce::String markLabel(double db)
    {
        if (std::isinf(db))
            return "-inf";
        return (db > 0.0 ? "+" : "") + juce::String(juce::roundToInt(db));
    }

    struct Mark
    {
        double db = 0.0;
        float y = 0.0f;         ///< pixel position: `top` at maxDb, `bottom` at minDb and below
        bool showTick = false;  ///< false when it would merge with a more important tick
        bool showLabel = false; ///< false when its label would overlap a more important one
    };
    using Marks = std::array<Mark, markDbs.size()>;

    /** Pixel position of a dB value on a scale running from `top` (+6 dB) down to `bottom` (-inf). */
    static float yForDb(double db, float top, float bottom) noexcept
    {
        return bottom - static_cast<float>(toProportion(db)) * (bottom - top);
    }

    /** Place the marks on a scale whose +6 dB end is at pixel `top` and whose -inf end is at
        `bottom` (top < bottom, y grows downwards). Labels are kept in priority order while they
        are at least `labelHeight` from every label already kept; ticks likewise with `minTickGap`.
        Doesn't allocate, so paint() may call it. */
    static Marks layoutMarks(float top, float bottom, float labelHeight, float minTickGap = 3.0f) noexcept
    {
        Marks marks{};
        for (size_t i = 0; i < markDbs.size(); ++i)
        {
            marks[i].db = markDbs[i];
            marks[i].y = yForDb(markDbs[i], top, bottom);
        }

        const auto keep = [&marks](float minGap, bool Mark::* shown)
        {
            for (const auto i : priority)
            {
                bool fits = true;
                for (const auto& other : marks)
                    if (other.*shown && std::abs(other.y - marks[i].y) < minGap)
                        fits = false;
                marks[i].*shown = fits;
            }
        };
        keep(labelHeight, &Mark::showLabel);
        keep(minTickGap, &Mark::showTick);
        return marks;
    }

    // --- peak hold ------------------------------------------------------------------------------

    /** A meter's peak-hold line: jumps up with the level, holds for holdMs, then falls at
        fallDbPerSecond until it meets the level again. Owned by one meter; message thread. */
    struct PeakHold
    {
        static constexpr double holdMs = 1500.0;
        static constexpr double fallDbPerSecond = 20.0;

        double db = -std::numeric_limits<double>::infinity();
        double raisedAtMs = 0.0;
        double lastUpdateMs = 0.0;

        /** Feed the current level in dB at `nowMs` (any monotonic millisecond clock). */
        void update(double levelDb, double nowMs) noexcept
        {
            if (levelDb >= db)
            {
                db = levelDb;
                raisedAtMs = nowMs;
            }
            else if (nowMs > raisedAtMs + holdMs)
            {
                // Fall only for the time since the hold ran out (or since the last update).
                const auto fallingForMs = nowMs - juce::jmax(lastUpdateMs, raisedAtMs + holdMs);
                db = juce::jmax(levelDb, db - fallDbPerSecond * fallingForMs / 1000.0);
            }
            lastUpdateMs = nowMs;
        }

        void reset() noexcept { *this = {}; }
    };
};

} // namespace gedit::ui
