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

namespace gedit::core
{

/** Text formatting and parsing for clock and musical time, shared by every view so times look
    the same everywhere. Pure functions, safe from any thread. */
namespace timeformat
{

/** How much of the seconds fraction formatMinSec shows. */
enum class Precision
{
    wholeSeconds, ///< "1:05"     (rounded to the nearest second)
    tenths,       ///< "1:05.3"
    milliseconds  ///< "1:05.250"
};

/** Clock time as "m:ss" with optional fraction. Negative times show as 0:00. */
juce::String formatMinSec(double seconds, Precision precision = Precision::wholeSeconds);

/** Parse "m:ss[.fff]" or plain seconds ("65.25"). Returns 0 for empty text; never negative. */
double parseMinSec(const juce::String& text);

/** Whether a musical time is a point on the timeline (counted from 1, like Ableton's "1. 1. 1")
    or a duration (counted from 0, "4. 0. 0"). */
enum class MusicalKind
{
    position,
    length
};

/** "bars. beats. sixteenths", e.g. beat 33 in 4/4 -> "  9. 2. 1". The bar field is right-aligned
    to `barFieldWidth` characters so fixed-width displays don't jump. */
juce::String formatBarsBeatsSixteenths(double beats, int beatsPerBar, MusicalKind kind, int barFieldWidth = 3);

/** Inverse of formatBarsBeatsSixteenths. Accepts '.', ':', ',' or spaces as separators; missing
    trailing parts default to the start of the bar/beat. */
double parseBarsBeatsSixteenths(const juce::String& text, int beatsPerBar, MusicalKind kind);

} // namespace timeformat

} // namespace gedit::core
