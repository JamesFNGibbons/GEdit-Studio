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

#include <vector>

namespace gedit::dsp::analysis
{

struct AnalysisFeatures;
struct BeatGridEstimate;

/** Finds where the beats of a recording really are when its tempo drifts (a live drummer, a vinyl rip
    whose speed wanders), for warp markers (issue #34), and the transients a user may want to place
    markers on.

    BeatTracker lays a steady grid over the whole track; this follows the music from it. Starting on
    the grid's first audible beat, it looks for each next beat about one beat period on, takes the
    strongest attack near there (weighted towards where it expected it) and lets the period follow
    what it found, so slow drift is tracked beat by beat. Beats where nothing clear is found are left
    out rather than guessed, so they never pull a marker off the music.

    Stateless. Any thread except the audio thread: it allocates. */
class BeatFollower
{
public:
    /** The beats of the music, in seconds, in order, following its drift from `grid` (whose period
        is the average beat). Empty if the grid is invalid or there is no attack envelope. */
    static std::vector<double> followBeats(const AnalysisFeatures& features, const BeatGridEstimate& grid);

    /** Clear onsets (drum hits, plucked notes), in seconds, in order: peaks of the attack envelope
        well above their surroundings, at least 50 ms apart. */
    static std::vector<double> findTransients(const AnalysisFeatures& features);
};

} // namespace gedit::dsp::analysis
