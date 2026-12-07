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

#include "Core/TimeFormat.h"

namespace gedit::core
{

class TimeFormatTests : public juce::UnitTest
{
public:
    TimeFormatTests() : juce::UnitTest("TimeFormat", "GEdit") {}

    void runTest() override
    {
        using namespace timeformat;

        beginTest("Clock time");
        expectEquals(formatMinSec(0.0), juce::String("0:00"));
        expectEquals(formatMinSec(65.4), juce::String("1:05"));
        expectEquals(formatMinSec(59.6), juce::String("1:00"));
        expectEquals(formatMinSec(-3.0), juce::String("0:00"));
        expectEquals(formatMinSec(65.25, Precision::tenths), juce::String("1:05.2"));
        expectEquals(formatMinSec(65.25, Precision::milliseconds), juce::String("1:05.250"));
        expectEquals(formatMinSec(3725.0), juce::String("62:05"));

        beginTest("Clock time parsing");
        expectWithinAbsoluteError(parseMinSec("1:05.250"), 65.25, 1e-9);
        expectWithinAbsoluteError(parseMinSec("65.25"), 65.25, 1e-9);
        expectWithinAbsoluteError(parseMinSec(" 0:30 "), 30.0, 1e-9);
        expectWithinAbsoluteError(parseMinSec("-4"), 0.0, 1e-9);
        expectWithinAbsoluteError(parseMinSec(formatMinSec(123.456, Precision::milliseconds)), 123.456, 1e-9);

        beginTest("Bars, beats, sixteenths");
        expectEquals(formatBarsBeatsSixteenths(0.0, 4, MusicalKind::position), juce::String("  1. 1. 1"));
        expectEquals(formatBarsBeatsSixteenths(33.0, 4, MusicalKind::position), juce::String("  9. 2. 1"));
        expectEquals(formatBarsBeatsSixteenths(33.75, 4, MusicalKind::position), juce::String("  9. 2. 4"));
        expectEquals(formatBarsBeatsSixteenths(16.0, 4, MusicalKind::length), juce::String("  4. 0. 0"));
        expectEquals(formatBarsBeatsSixteenths(0.9999999, 4, MusicalKind::position), juce::String("  1. 2. 1"));
        expectEquals(formatBarsBeatsSixteenths(7.0, 3, MusicalKind::position), juce::String("  3. 2. 1"));

        beginTest("Bars, beats, sixteenths parsing");
        expectWithinAbsoluteError(parseBarsBeatsSixteenths("9. 2. 1", 4, MusicalKind::position), 33.0, 1e-9);
        expectWithinAbsoluteError(parseBarsBeatsSixteenths("9.2.4", 4, MusicalKind::position), 33.75, 1e-9);
        expectWithinAbsoluteError(parseBarsBeatsSixteenths("5", 4, MusicalKind::position), 16.0, 1e-9);
        expectWithinAbsoluteError(parseBarsBeatsSixteenths("4. 0. 0", 4, MusicalKind::length), 16.0, 1e-9);
        expectWithinAbsoluteError(parseBarsBeatsSixteenths("0.0.0", 4, MusicalKind::position), 0.0, 1e-9);
    }
};

static TimeFormatTests timeFormatTests;

} // namespace gedit::core
