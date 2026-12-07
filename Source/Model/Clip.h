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

#include <juce_graphics/juce_graphics.h>

namespace gedit::model
{

/** A region of a source file placed on a track's timeline.

    Source times are seconds into the source file. The timeline position is in beats
    (beat 0 = bar 1, beat 1) so clips stay on the grid. Playback is at the source's own
    tempo, so a clip's length in beats is its source length divided by seconds-per-beat. */
struct Clip
{
    juce::Uuid id;
    juce::Uuid sourceId; ///< the model::Source it plays
    juce::String name;
    juce::Colour colour;
    double sourceStartSeconds = 0.0;
    double sourceEndSeconds = 0.0;
    double timelineStartBeats = 0.0;
    float gainDb = 0.0f;

    double getSourceLengthSeconds() const noexcept { return sourceEndSeconds - sourceStartSeconds; }

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const Clip&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

} // namespace gedit::model
