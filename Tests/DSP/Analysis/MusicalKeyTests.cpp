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

#include <juce_core/juce_core.h>

namespace gedit::dsp::analysis
{

class MusicalKeyTests : public juce::UnitTest
{
public:
    MusicalKeyTests() : juce::UnitTest("MusicalKey", "GEdit") {}

    void runTest() override
    {
        beginTest("Names use the usual spellings, in Unicode or ASCII");
        {
            expectEquals(MusicalKey{9, true}.getName(), juce::String("A minor"));
            expectEquals(MusicalKey{0, false}.getName(), juce::String("C major"));
            expectEquals(MusicalKey{6, false}.getName(), juce::String(juce::CharPointer_UTF8("F\xe2\x99\xaf major")));
            expectEquals(MusicalKey{6, false}.getName(MusicalKey::Accidentals::ascii), juce::String("F# major"));
            expectEquals(MusicalKey{1, false}.getName(MusicalKey::Accidentals::ascii), juce::String("Db major"));
            expectEquals(MusicalKey{1, true}.getName(MusicalKey::Accidentals::ascii), juce::String("C# minor"));
            expectEquals(MusicalKey{3, true}.getName(), juce::String(juce::CharPointer_UTF8("E\xe2\x99\xad minor")));
            expectEquals(MusicalKey{10, true}.getShortName(MusicalKey::Accidentals::ascii), juce::String("Bbm"));
            expectEquals(MusicalKey{9, true}.getShortName(), juce::String("Am"));
            expectEquals(MusicalKey{7, false}.getShortName(), juce::String("G"));
        }

        beginTest("Camelot codes for all 24 keys");
        {
            // Pitch class -> Camelot code, majors then minors.
            const char* majors[12] = {"8B", "3B", "10B", "5B", "12B", "7B", "2B", "9B", "4B", "11B", "6B", "1B"};
            const char* minors[12] = {"5A", "12A", "7A", "2A", "9A", "4A", "11A", "6A", "1A", "8A", "3A", "10A"};
            for (int tonic = 0; tonic < 12; ++tonic)
            {
                expectEquals(MusicalKey{tonic, false}.getCamelot(), juce::String(majors[tonic]));
                expectEquals(MusicalKey{tonic, true}.getCamelot(), juce::String(minors[tonic]));
            }
        }

        beginTest("Relative keys share a Camelot number");
        {
            for (int tonic = 0; tonic < 12; ++tonic)
                for (const auto minor : {false, true})
                {
                    const MusicalKey key{tonic, minor};
                    const auto relative = key.getRelative();
                    expect(relative.isMinor != key.isMinor);
                    expectEquals(relative.getCamelotNumber(), key.getCamelotNumber());
                    expect(relative.getRelative() == key);
                }
            expect(MusicalKey{9, true}.getRelative() == MusicalKey{0, false});
        }
    }
};

static MusicalKeyTests musicalKeyTests;

} // namespace gedit::dsp::analysis
