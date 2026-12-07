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

#include "Model/ClipTiming.h"

#include <juce_core/juce_core.h>

namespace gedit::model
{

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
