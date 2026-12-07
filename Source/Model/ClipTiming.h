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

#include "BeatGrid.h"
#include "Clip.h"

namespace gedit::model
{

/** How a clip's audio maps onto the timeline: the one place that converts between seconds of a clip's
    source and timeline beats. Everything that needs a clip's length or end, or the source position under
    a beat (the edit operations, the arrangement and clip views, the renderer), goes through it.

    Today every clip plays at its source's own speed, so one timeline beat covers the project grid's
    secondsPerBeat() of source audio, whatever the source's own tempo. Time-stretching (warping, per-clip
    pitch, warp markers) changes this class rather than its callers.

    A small value that copies the project grid: get one from Edit::getClipTiming() or make one from a
    grid. Any thread; it never allocates. */
class ClipTiming
{
public:
    /** The shortest a trim or a region change can make a clip, in timeline beats. */
    static constexpr double minLengthBeats = 1.0 / 64.0;

    explicit ClipTiming(const BeatGrid& projectGrid) noexcept : grid(projectGrid) {}

    /** Seconds of the clip's source audio played per timeline beat. */
    double sourceSecondsPerBeat(const Clip&) const noexcept { return grid.secondsPerBeat(); }
    /** Seconds of source audio played per second of the timeline (1 while clips play at source speed). */
    double playbackRate(const Clip& c) const noexcept { return sourceSecondsPerBeat(c) / grid.secondsPerBeat(); }

    /** A span of the clip's source audio, in seconds, as timeline beats. */
    double sourceSecondsToBeats(const Clip& c, double seconds) const noexcept
    {
        return seconds / sourceSecondsPerBeat(c);
    }
    /** A span of timeline beats as seconds of the clip's source audio. */
    double beatsToSourceSeconds(const Clip& c, double beats) const noexcept { return beats * sourceSecondsPerBeat(c); }

    /** The clip's length on the timeline, in beats. */
    double lengthBeats(const Clip& c) const noexcept { return sourceSecondsToBeats(c, c.getSourceLengthSeconds()); }
    /** Where the clip ends on the timeline, in beats. */
    double endBeats(const Clip& c) const noexcept { return c.timelineStartBeats + lengthBeats(c); }

    /** The position in the source (seconds) that plays at a timeline beat. The beat may be outside the
        clip: the mapping carries on past its edges. */
    double beatToSourceSeconds(const Clip& c, double beat) const noexcept
    {
        return c.sourceStartSeconds + beatsToSourceSeconds(c, beat - c.timelineStartBeats);
    }
    /** The timeline beat at which a position in the source (seconds) would play. It may be outside the clip. */
    double sourceSecondsToBeat(const Clip& c, double sourceSeconds) const noexcept
    {
        return c.timelineStartBeats + sourceSecondsToBeats(c, sourceSeconds - c.sourceStartSeconds);
    }

    /** The clip with its left edge moved to `newStartBeats` while the audio under it stays put. The edge
        is limited to the start of the source (and of the timeline) and to minLengthBeats before the end. */
    Clip withStartTrimmed(Clip c, double newStartBeats) const noexcept;
    /** The clip with its right edge moved to `newEndBeats`, limited to minLengthBeats after its start and
        to the end of its source (`sourceLengthSeconds`). */
    Clip withEndTrimmed(Clip c, double newEndBeats, double sourceLengthSeconds) const noexcept;

    const BeatGrid& getProjectGrid() const noexcept { return grid; }

private:
    BeatGrid grid;
};

} // namespace gedit::model
