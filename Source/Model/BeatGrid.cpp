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

#include "BeatGrid.h"

#include <cmath>

namespace gedit::model
{

BeatGrid::BeatGrid(double newBpm, double firstBeat, int beats) : firstBeatSeconds(firstBeat)
{
    setBpm(newBpm);
    setBeatsPerBar(beats);
}

void BeatGrid::setBpm(double newBpm)
{
    jassert(newBpm > 0.0);
    bpm = juce::jlimit(20.0, 999.0, newBpm);
}

void BeatGrid::setBeatsPerBar(int beats)
{
    jassert(beats > 0);
    beatsPerBar = juce::jmax(1, beats);
}

double BeatGrid::beatToSeconds(double beat) const noexcept { return firstBeatSeconds + beat * secondsPerBeat(); }

double BeatGrid::secondsToBeat(double seconds) const noexcept
{
    return (seconds - firstBeatSeconds) / secondsPerBeat();
}

double BeatGrid::snap(double seconds, double division) const noexcept
{
    if (division <= 0.0)
        return seconds;

    const auto steps = std::round(secondsToBeat(seconds) / division);
    return beatToSeconds(steps * division);
}

bool BeatGrid::isDownbeat(double beat) const noexcept
{
    const auto rounded = std::round(beat);
    if (std::abs(beat - rounded) > 1.0e-6)
        return false;

    const auto b = static_cast<long long>(rounded);
    return ((b % beatsPerBar) + beatsPerBar) % beatsPerBar == 0;
}

} // namespace gedit::model
