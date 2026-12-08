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

#include "Model/ClipTiming.h"

#include <juce_core/juce_core.h>

#include <cstddef>

namespace gedit::model
{

double ClipTiming::sourceSecondsToWarpBeat(const Clip& c, double sourceSeconds) const noexcept
{
    const auto spb = sourceSecondsPerBeat(c);
    if (!usesMarkers(c))
        return sourceSeconds / spb;

    // Piecewise linear through the anchors; the source's own tempo before the first and after the last.
    const auto& m = c.warpMarkers;
    if (sourceSeconds <= m.front().sourceSeconds)
        return m.front().beat + (sourceSeconds - m.front().sourceSeconds) / spb;
    if (sourceSeconds >= m.back().sourceSeconds)
        return m.back().beat + (sourceSeconds - m.back().sourceSeconds) / spb;

    for (std::size_t i = 1; i < m.size(); ++i)
    {
        if (sourceSeconds >= m[i].sourceSeconds)
            continue;
        const auto& a = m[i - 1];
        const auto& b = m[i];
        const auto span = b.sourceSeconds - a.sourceSeconds;
        return span > 0.0 ? a.beat + (sourceSeconds - a.sourceSeconds) * (b.beat - a.beat) / span : a.beat;
    }
    return m.back().beat;
}

double ClipTiming::warpBeatToSourceSeconds(const Clip& c, double warpBeat) const noexcept
{
    const auto spb = sourceSecondsPerBeat(c);
    if (!usesMarkers(c))
        return warpBeat * spb;

    const auto& m = c.warpMarkers;
    if (warpBeat <= m.front().beat)
        return m.front().sourceSeconds + (warpBeat - m.front().beat) * spb;
    if (warpBeat >= m.back().beat)
        return m.back().sourceSeconds + (warpBeat - m.back().beat) * spb;

    for (std::size_t i = 1; i < m.size(); ++i)
    {
        if (warpBeat >= m[i].beat)
            continue;
        const auto& a = m[i - 1];
        const auto& b = m[i];
        const auto span = b.beat - a.beat;
        return span > 0.0 ? a.sourceSeconds + (warpBeat - a.beat) * (b.sourceSeconds - a.sourceSeconds) / span
                          : a.sourceSeconds;
    }
    return m.back().sourceSeconds;
}

double ClipTiming::playbackRateAt(const Clip& c, double beat) const noexcept
{
    if (!usesMarkers(c))
        return playbackRate(c);

    // The slope of the beat line around the source position under the beat.
    const auto warpBeat = sourceSecondsToWarpBeat(c, beatToSourceSeconds(c, beat));
    const auto& m = c.warpMarkers;
    for (std::size_t i = 1; i < m.size(); ++i)
    {
        if (warpBeat < m[i - 1].beat || warpBeat >= m[i].beat)
            continue;
        const auto beats = m[i].beat - m[i - 1].beat;
        if (beats > 0.0)
            return (m[i].sourceSeconds - m[i - 1].sourceSeconds) / beats / grid.secondsPerBeat();
    }
    return playbackRate(c);
}

Clip ClipTiming::withStartTrimmed(Clip c, double newStartBeats) const noexcept
{
    const auto earliest = juce::jmax(0.0, sourceSecondsToBeat(c, 0.0));
    const auto latest = endBeats(c) - minLengthBeats;
    const auto start = juce::jlimit(earliest, latest, newStartBeats);

    c.sourceStartSeconds = juce::jmax(0.0, beatToSourceSeconds(c, start));
    c.timelineStartBeats = start;
    return c;
}

Clip ClipTiming::withEndTrimmed(Clip c, double newEndBeats, double sourceLengthSeconds) const noexcept
{
    const auto earliest = c.timelineStartBeats + minLengthBeats;
    const auto latest = sourceSecondsToBeat(c, sourceLengthSeconds);
    const auto end = juce::jlimit(earliest, juce::jmax(earliest, latest), newEndBeats);

    c.sourceEndSeconds = beatToSourceSeconds(c, end);
    return c;
}

} // namespace gedit::model
