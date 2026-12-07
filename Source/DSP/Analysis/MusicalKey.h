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

namespace gedit::dsp::analysis
{

/** A major or minor key, with the names DJs use: standard notation ("F♯ major", "Am") and Camelot ("8A").
    Small value type; any thread. */
struct MusicalKey
{
    /** How to write sharps and flats. */
    enum class Accidentals
    {
        unicode, ///< "F♯", "B♭"
        ascii    ///< "F#", "Bb"
    };

    /** Pitch class of the tonic: 0 = C, 1 = C♯/D♭, ... 9 = A, 11 = B. */
    int tonic = 0;
    bool isMinor = false;

    /** Full name, e.g. "A minor", "F♯ major", "E♭ minor". Spelled the usual way for each key (D♭ major but C♯ minor).
        Any thread. */
    juce::String getName(Accidentals accidentals = Accidentals::unicode) const;

    /** Short name, e.g. "Am", "F♯", "E♭m". Any thread. */
    juce::String getShortName(Accidentals accidentals = Accidentals::unicode) const;

    /** Camelot wheel number, 1..12 (C major and A minor are 8). Any thread. */
    int getCamelotNumber() const noexcept;

    /** Camelot code, e.g. "8B" for C major, "8A" for A minor. Any thread. */
    juce::String getCamelot() const;

    /** The relative major or minor (A minor <-> C major). Any thread. */
    MusicalKey getRelative() const noexcept;

    bool operator==(const MusicalKey&) const = default;
};

} // namespace gedit::dsp::analysis
