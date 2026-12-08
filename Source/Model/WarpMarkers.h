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

#include "Clip.h"
#include "ClipTiming.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace gedit::model
{

/** The rules and maths of a clip's warp markers (issue #34), as pure functions on a marker list, so
    Edit's marker operations, the sample editor and the tests share them.

    A valid list is strictly increasing in both source seconds and beats, with neighbours at least
    minGapSeconds and minGapBeats apart: the beat line (see ClipTiming) then never runs backwards or
    jumps. Every function keeps a valid list valid. Any thread; they allocate only where they return or
    grow a vector, so not on the audio thread. */
class WarpMarkers
{
public:
    /** The closest two markers may be in source time, in seconds. */
    static constexpr double minGapSeconds = 0.005;
    /** The closest two markers may be on the beat line, in beats. */
    static constexpr double minGapBeats = 1.0 / 64.0;

    /** True if `markers` is strictly increasing in both source seconds and beats, by the minimum gaps. */
    static bool isValid(const std::vector<WarpMarker>& markers) noexcept;

    /** `markers` made valid: sorted by source seconds, and any marker that doesn't move on from the
        one kept before it by the minimum gaps in both dimensions dropped. */
    static std::vector<WarpMarker> sanitised(std::vector<WarpMarker> markers);

    /** Inserts `marker` in order. Rejected (nullopt, the list unchanged) if it would be closer than the
        minimum gaps to a neighbour or cross one in either dimension; otherwise returns its index. */
    static std::optional<std::size_t> insert(std::vector<WarpMarker>& markers, WarpMarker marker);

    /** A closed interval a marker may move within without reaching a neighbour. */
    struct Limits
    {
        double lowest = 0.0;
        double highest = 0.0;

        double clamp(double value) const noexcept
        {
            return value < lowest ? lowest : (value > highest ? highest : value);
        }
    };
    /** Where marker `index` may move in source seconds (never before 0). */
    static Limits sourceLimits(const std::vector<WarpMarker>& markers, std::size_t index) noexcept;
    /** Where marker `index` may move on the beat line. */
    static Limits beatLimits(const std::vector<WarpMarker>& markers, std::size_t index) noexcept;

    /** The beat marker `index` of `clip` needs so that it plays at `timelineBeat` while every other
        marker inside the clip stays where it plays now, limited so it never reaches a neighbour.
        nullopt where the marker can't move on the timeline: the clip's start pins it (it is at or
        before the clip start, with nothing between to stretch). */
    static std::optional<double> beatForTimelinePosition(const Clip& clip, const ClipTiming& timing, std::size_t index,
                                                         double timelineBeat) noexcept;

    /** A marker at `sourceSeconds` that keeps the clip sounding exactly as it does now: on the beat its
        beat line already gives that position. */
    static WarpMarker markerAt(const Clip& clip, const ClipTiming& timing, double sourceSeconds) noexcept;

    /** Adds anchors at the clip's start and end where `markers` has none at or beyond them, on the
        beats the mapping already gives them (with `markers` as the clip's markers), so nothing moves.
        With them, dragging a marker inside the clip stretches only the audio between its neighbours,
        as in Ableton. Returns how many were added. */
    static int addEdgeAnchors(const Clip& clip, const ClipTiming& timing, std::vector<WarpMarker>& markers);

    /** Settings for markersFromBeats. */
    struct AutoWarpOptions
    {
        /** One marker every this many detected beats: 4 (one per bar in 4/4) for gentle drift, 1 for a
            heavily drifting recording. */
        int beatsPerMarker = 4;
        /** The source's bar 1, in source seconds: the detected beat nearest it is a marker, and the
            others are counted from it. */
        double downbeatSeconds = 0.0;
        /** The source's average beat length, in seconds; it starts the count of beats between
            detections (so a missed beat still counts). 0: the median spacing of the beats. */
        double secondsPerBeat = 0.0;
    };

    /** Markers that pin detected beats (source seconds, e.g. dsp::analysis::TrackAnalysis's tracked
        beats) to whole beats: the beat nearest the downbeat on `downbeatBeat`, and every
        beatsPerMarker-th beat from it on the whole beat it is counted to. Between markers the beat line
        is linear, so a recording whose tempo drifts plays on a steady grid. Detections closer together
        than a quarter of a beat count as one. Empty if fewer than two beats are given. */
    static std::vector<WarpMarker> markersFromBeats(const std::vector<double>& beatTimes,
                                                    const AutoWarpOptions& options, double downbeatBeat);
};

} // namespace gedit::model
