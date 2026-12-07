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

namespace gedit::model
{

/** Musical grid laid over a source track: tempo, where beat 1 lands, and bar length.
    All times are in seconds relative to the start of the source audio. */
class BeatGrid
{
public:
    BeatGrid() = default;
    BeatGrid(double bpm, double firstBeatSeconds = 0.0, int beatsPerBar = 4);

    double getBpm() const noexcept { return bpm; }
    void setBpm(double newBpm);

    double getFirstBeatSeconds() const noexcept { return firstBeatSeconds; }
    void setFirstBeatSeconds(double seconds) noexcept { firstBeatSeconds = seconds; }

    int getBeatsPerBar() const noexcept { return beatsPerBar; }
    void setBeatsPerBar(int beats);

    double secondsPerBeat() const noexcept { return 60.0 / bpm; }
    double secondsPerBar() const noexcept { return secondsPerBeat() * beatsPerBar; }

    double beatToSeconds(double beat) const noexcept;
    double secondsToBeat(double seconds) const noexcept;
    double barToSeconds(double bar) const noexcept { return beatToSeconds(bar * beatsPerBar); }

    /** Snap a time to the nearest grid line. `division` is beats per grid step:
        1.0 = beat, 0.25 = 1/16th note, 4.0 = bar (in 4/4). */
    double snap(double seconds, double division = 1.0) const noexcept;

    bool isDownbeat(double beat) const noexcept;

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const BeatGrid&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE

private:
    double bpm = 120.0;
    double firstBeatSeconds = 0.0;
    int beatsPerBar = 4;
};

} // namespace gedit::model
