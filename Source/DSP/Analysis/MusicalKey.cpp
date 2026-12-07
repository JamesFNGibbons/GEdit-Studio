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

#include "DSP/Analysis/MusicalKey.h"

namespace gedit::dsp::analysis
{

namespace
{

struct Spelling
{
    char letter;
    int accidental; // -1 flat, 0 natural, +1 sharp
};

// Conventional spellings (as on the Camelot wheel): flats for D♭, E♭, A♭, B♭ major; sharps for C♯, F♯, G♯ minor.
constexpr Spelling majorSpellings[12] = {{'C', 0}, {'D', -1}, {'D', 0},  {'E', -1}, {'E', 0},  {'F', 0},
                                         {'F', 1}, {'G', 0},  {'A', -1}, {'A', 0},  {'B', -1}, {'B', 0}};
constexpr Spelling minorSpellings[12] = {{'C', 0}, {'C', 1}, {'D', 0}, {'E', -1}, {'E', 0},  {'F', 0},
                                         {'F', 1}, {'G', 0}, {'G', 1}, {'A', 0},  {'B', -1}, {'B', 0}};

int wrap(int pitchClass) noexcept { return ((pitchClass % 12) + 12) % 12; }

juce::String tonicName(const MusicalKey& key, MusicalKey::Accidentals accidentals)
{
    const auto& spelling = (key.isMinor ? minorSpellings : majorSpellings)[wrap(key.tonic)];
    juce::String name = juce::String::charToString(static_cast<juce::juce_wchar>(spelling.letter));
    const auto unicode = accidentals == MusicalKey::Accidentals::unicode;
    if (spelling.accidental > 0)
        name << (unicode ? juce::String(juce::CharPointer_UTF8("\xe2\x99\xaf")) : juce::String("#"));
    else if (spelling.accidental < 0)
        name << (unicode ? juce::String(juce::CharPointer_UTF8("\xe2\x99\xad")) : juce::String("b"));
    return name;
}

} // namespace

juce::String MusicalKey::getName(Accidentals accidentals) const
{
    return tonicName(*this, accidentals) + (isMinor ? " minor" : " major");
}

juce::String MusicalKey::getShortName(Accidentals accidentals) const
{
    return tonicName(*this, accidentals) + (isMinor ? "m" : "");
}

int MusicalKey::getCamelotNumber() const noexcept
{
    // Camelot numbers step by fifths; C major / A minor sit at 8.
    const auto majorTonic = isMinor ? wrap(tonic + 3) : wrap(tonic);
    return (majorTonic * 7 + 7) % 12 + 1;
}

juce::String MusicalKey::getCamelot() const { return juce::String(getCamelotNumber()) + (isMinor ? "A" : "B"); }

MusicalKey MusicalKey::getRelative() const noexcept
{
    return isMinor ? MusicalKey{wrap(tonic + 3), false} : MusicalKey{wrap(tonic - 3), true};
}

} // namespace gedit::dsp::analysis
