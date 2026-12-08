/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "BeatGrid.h"
#include "Clip.h"

#include <cstddef>

namespace gedit::model
{

/** How a clip's audio maps onto the timeline: the one place that converts between seconds of a clip's
    source and timeline beats. Everything that needs a clip's length or end, or the source position under
    a beat (the edit operations, the arrangement and clip views, the renderer), goes through it.

    The mapping goes through the clip's warp beat line: a beat for every position in its source.
    - An unwarped clip plays at its source's own speed: its beat line counts the project grid's
      secondsPerBeat() of source audio per beat, whatever the source's own tempo.
    - A warped clip (Clip::warp, with its source's tempo known) is time-stretched to the project tempo:
      its beat line counts the source's own beats (60 / Clip::sourceBpm seconds each), so one beat of
      the source plays in one timeline beat.
    - A warped clip with warp markers (Clip::warpMarkers, issue #34) follows them: the beat line is
      piecewise linear through the anchors, and carries on at the source's own tempo before the first
      and after the last.
    A clip plays its beat line from the beat of its source start, placed at timelineStartBeats.

    A small value that copies the project grid: get one from Edit::getClipTiming() or make one from a
    grid. Any thread; it never allocates. */
class ClipTiming
{
public:
    /** The shortest a trim or a region change can make a clip, in timeline beats. */
    static constexpr double minLengthBeats = 1.0 / 64.0;

    explicit ClipTiming(const BeatGrid& projectGrid) noexcept : grid(projectGrid) {}

    /** True if the clip is time-stretched to the project tempo: warp is on and its source's tempo is
        known. */
    static bool isWarped(const Clip& c) noexcept { return c.warp && c.sourceBpm > 0.0; }

    /** Seconds of the clip's source audio played per timeline beat (between warp markers it may differ:
        see playbackRateAt). */
    double sourceSecondsPerBeat(const Clip& c) const noexcept
    {
        return isWarped(c) ? 60.0 / c.sourceBpm : grid.secondsPerBeat();
    }
    /** Seconds of source audio played per second of the timeline: 1 for an unwarped clip, project
        tempo / source tempo for a warped one. */
    double playbackRate(const Clip& c) const noexcept { return sourceSecondsPerBeat(c) / grid.secondsPerBeat(); }
    /** The playback rate at a timeline beat (it changes at warp markers). */
    double playbackRateAt(const Clip& c, double beat) const noexcept;

    /** A span of the clip's source audio, in seconds, as timeline beats (at its constant rate, ignoring
        warp markers: for fade lengths and other short spans). */
    double sourceSecondsToBeats(const Clip& c, double seconds) const noexcept
    {
        return seconds / sourceSecondsPerBeat(c);
    }
    /** A span of timeline beats as seconds of the clip's source audio (at its constant rate). */
    double beatsToSourceSeconds(const Clip& c, double beats) const noexcept { return beats * sourceSecondsPerBeat(c); }

    /** The clip's beat line: the beat a position in its source (seconds) is on. */
    double sourceSecondsToWarpBeat(const Clip& c, double sourceSeconds) const noexcept;
    /** The clip's beat line backwards: the position in its source (seconds) on a beat. */
    double warpBeatToSourceSeconds(const Clip& c, double warpBeat) const noexcept;

    /** The clip's length on the timeline, in beats. */
    double lengthBeats(const Clip& c) const noexcept
    {
        if (usesMarkers(c))
            return sourceSecondsToWarpBeat(c, c.sourceEndSeconds) - sourceSecondsToWarpBeat(c, c.sourceStartSeconds);
        return sourceSecondsToBeats(c, c.getSourceLengthSeconds());
    }
    /** Where the clip ends on the timeline, in beats. */
    double endBeats(const Clip& c) const noexcept { return c.timelineStartBeats + lengthBeats(c); }

    /** The position in the source (seconds) that plays at a timeline beat. The beat may be outside the
        clip: the mapping carries on past its edges. */
    double beatToSourceSeconds(const Clip& c, double beat) const noexcept
    {
        if (usesMarkers(c))
            return warpBeatToSourceSeconds(c, sourceSecondsToWarpBeat(c, c.sourceStartSeconds) + beat -
                                                  c.timelineStartBeats);
        return c.sourceStartSeconds + beatsToSourceSeconds(c, beat - c.timelineStartBeats);
    }
    /** The timeline beat at which a position in the source (seconds) would play. It may be outside the clip. */
    double sourceSecondsToBeat(const Clip& c, double sourceSeconds) const noexcept
    {
        if (usesMarkers(c))
            return c.timelineStartBeats + sourceSecondsToWarpBeat(c, sourceSeconds) -
                   sourceSecondsToWarpBeat(c, c.sourceStartSeconds);
        return c.timelineStartBeats + sourceSecondsToBeats(c, sourceSeconds - c.sourceStartSeconds);
    }

    /** A stretch of a clip that plays at one constant rate. */
    struct Segment
    {
        double sourceStartSeconds = 0.0;
        double sourceEndSeconds = 0.0;
        double timelineStartBeats = 0.0;
        double sourceSecondsPerBeat = 0.5;
    };

    /** The clip cut at its warp markers into stretches of constant rate, in order: one segment for a
        clip without markers. Calls fn(const Segment&) for each. */
    template <typename Fn>
    void forEachSegment(const Clip& c, Fn&& fn) const
    {
        if (!usesMarkers(c))
        {
            fn(Segment{c.sourceStartSeconds, c.sourceEndSeconds, c.timelineStartBeats, sourceSecondsPerBeat(c)});
            return;
        }
        auto from = c.sourceStartSeconds;
        for (std::size_t i = 0; i <= c.warpMarkers.size() && from < c.sourceEndSeconds; ++i)
        {
            const auto to = i < c.warpMarkers.size() ? juce::jmin(c.warpMarkers[i].sourceSeconds, c.sourceEndSeconds)
                                                     : c.sourceEndSeconds;
            if (to <= from)
                continue;
            const auto startBeat = sourceSecondsToBeat(c, from);
            const auto beats = sourceSecondsToBeat(c, to) - startBeat;
            fn(Segment{from, to, startBeat, beats > 0.0 ? (to - from) / beats : sourceSecondsPerBeat(c)});
            from = to;
        }
    }

    /** The clip with its left edge moved to `newStartBeats` while the audio under it stays put. The edge
        is limited to the start of the source (and of the timeline) and to minLengthBeats before the end. */
    Clip withStartTrimmed(Clip c, double newStartBeats) const noexcept;
    /** The clip with its right edge moved to `newEndBeats`, limited to minLengthBeats after its start and
        to the end of its source (`sourceLengthSeconds`). */
    Clip withEndTrimmed(Clip c, double newEndBeats, double sourceLengthSeconds) const noexcept;

    const BeatGrid& getProjectGrid() const noexcept { return grid; }

private:
    static bool usesMarkers(const Clip& c) noexcept { return isWarped(c) && !c.warpMarkers.empty(); }

    BeatGrid grid;
};

} // namespace gedit::model
