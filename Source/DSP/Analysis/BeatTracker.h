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

#include <juce_core/juce_core.h>

#include <vector>

namespace gedit::dsp::analysis
{

struct AnalysisFeatures;

/** Settings for BeatTracker. */
struct BeatTrackerOptions
{
    /** Beats per bar used to find downbeats (4 for 4/4). */
    int beatsPerBar = 4;

    /** How much stronger (relative, 0..1) the most accented beat of the bar must be than the next one before the
        downbeat is taken from accents rather than from where the music starts. */
    double accentThreshold = 0.12;
};

/** Beat and bar positions found by BeatTracker, ready for a model::BeatGrid. */
struct BeatGridEstimate
{
    /** Where bar 1 starts: the first downbeat at (or up to a quarter beat before) the first audible sound, so a
        silent lead-in is skipped. Suits model::BeatGrid::setFirstBeatSeconds. It can be very slightly negative
        (down to -30 ms) when the track starts right on a downbeat that was trimmed by a few milliseconds. */
    double firstDownbeatSeconds = 0.0;

    /** Seconds per beat the grid was built with. */
    double beatPeriodSeconds = 0.0;

    /** All grid beats from 0 s to the end of the audio. */
    std::vector<double> beatTimes;

    /** True when the bar position came from beat accents (louder kick or bass on beat 1); false when it fell back to
        the first audible beat. */
    bool downbeatFromAccents = false;

    /** How clearly one beat of the bar stands out, 0..1. */
    double downbeatConfidence = 0.0;

    bool isValid() const noexcept { return beatPeriodSeconds > 0.0; }
};

/** Finds beat phase and downbeats for a known, constant tempo. The attack envelope is folded over the beat period
    across the whole track and the strongest phase is taken as the beat (precise to a few milliseconds). Each
    beat's position in the bar is then scored by its low-band and overall level; a clearly accented one becomes the
    downbeat, otherwise the beat where the music starts does.

    Stateless apart from its options. Any thread except the audio thread. */
class BeatTracker
{
public:
    BeatTracker() = default;
    explicit BeatTracker(BeatTrackerOptions optionsToUse) : options(optionsToUse) {}

    /** Builds the beat grid for `bpm`. Returns an invalid estimate for silence or a non-positive tempo.
        Any thread except the audio thread. */
    BeatGridEstimate track(const AnalysisFeatures& features, double bpm) const;

private:
    BeatTrackerOptions options;
};

} // namespace gedit::dsp::analysis
