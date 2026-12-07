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

/** An audio file used by the edit. Clips refer to it by id.

    `bpm` and `firstBeatSeconds` describe the file itself (its own tempo and where its bar 1 is), as
    detected or set by the user. They are stored apart from the project grid, which never overwrites
    them (see Edit::getSourceGrid for the grid a file of unknown tempo uses). They place the file's
    clips on the grid. Until clips are time-stretched, a source whose bpm differs from the project tempo
    plays at its own speed (see ClipTiming). */
struct Source
{
    juce::Uuid id;
    juce::File file;
    double lengthSeconds = 0.0;
    double bpm = 0.0; ///< the file's own tempo; 0 = unknown
    double firstBeatSeconds = 0.0;
    /** Where the file's sound starts (io::DecodedAudio::soundStartSeconds), measured when it is
        decoded; 0 if unknown. Whole beats of silence before bar 1 are left out of the file's first
        clip, so a silent lead-in doesn't push its bar 1 onto the timeline's bar 2. Not saved. */
    double soundStartSeconds = 0.0;

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const Source&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

} // namespace gedit::model
