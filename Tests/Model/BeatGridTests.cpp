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

#include "Model/BeatGrid.h"

namespace gedit::model
{

class BeatGridTests : public juce::UnitTest
{
public:
    BeatGridTests() : juce::UnitTest("BeatGrid", "GEdit") {}

    void runTest() override
    {
        beginTest("Beat <-> seconds at 120 BPM");
        {
            BeatGrid grid(120.0);
            expectWithinAbsoluteError(grid.secondsPerBeat(), 0.5, 1e-9);
            expectWithinAbsoluteError(grid.beatToSeconds(8.0), 4.0, 1e-9);
            expectWithinAbsoluteError(grid.secondsToBeat(2.0), 4.0, 1e-9);
            expectWithinAbsoluteError(grid.barToSeconds(2.0), 4.0, 1e-9);
        }

        beginTest("First beat offset");
        {
            BeatGrid grid(128.0, 0.25);
            expectWithinAbsoluteError(grid.beatToSeconds(0.0), 0.25, 1e-9);
            expectWithinAbsoluteError(grid.secondsToBeat(grid.beatToSeconds(17.0)), 17.0, 1e-9);
        }

        beginTest("Snapping");
        {
            BeatGrid grid(120.0);
            expectWithinAbsoluteError(grid.snap(1.2, 1.0), 1.0, 1e-9);
            expectWithinAbsoluteError(grid.snap(1.3, 1.0), 1.5, 1e-9);
            expectWithinAbsoluteError(grid.snap(1.3, 4.0), 2.0, 1e-9);
            expectWithinAbsoluteError(grid.snap(0.07, 0.25), 0.125, 1e-9);
        }

        beginTest("Downbeats");
        {
            BeatGrid grid(120.0);
            expect(grid.isDownbeat(0.0));
            expect(grid.isDownbeat(8.0));
            expect(grid.isDownbeat(-4.0));
            expect(!grid.isDownbeat(3.0));
            expect(!grid.isDownbeat(4.5));
        }
    }
};

static BeatGridTests beatGridTests;

} // namespace gedit::model
