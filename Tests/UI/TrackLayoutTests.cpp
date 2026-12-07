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

#include "UI/Arrangement/TrackLayout.h"

namespace gedit::ui
{

class TrackLayoutTests : public juce::UnitTest
{
public:
    TrackLayoutTests() : juce::UnitTest("TrackLayout", "GEdit") {}

    void runTest() override
    {
        TrackLayout::Params p;
        p.availableHeight = 500;
        p.defaultHeight = 100;
        p.minHeight = 40;
        p.minDropArea = 40;
        p.maxFillDropArea = 48;
        p.minFillHeight = 120;

        beginTest("No tracks: the whole view is drop area");
        {
            const auto l = TrackLayout::compute({}, p);
            expectEquals(l.size(), 0);
            expectEquals(l.contentHeight, 500);
            expect(!l.trackAt(10).has_value());
            expectEquals(l.nearestTrack(10), -1);
            expectEquals(l.dropInsertIndex(10), 0);
            expectEquals(l.insertLineY(0), 0);
        }

        beginTest("A single unsized track fills the view, leaving a small drop area");
        {
            const auto l = TrackLayout::compute({0}, p);
            expectEquals(l.getHeight(0), 452);
            expectEquals(l.contentHeight, 500);

            auto small = p;
            small.availableHeight = 150; // only 30 px spare above the minimum fill height
            expectEquals(TrackLayout::compute({0}, small).getHeight(0), 120);
        }

        beginTest("A single sized track keeps its height, clamped to the view");
        {
            expectEquals(TrackLayout::compute({200}, p).getHeight(0), 200);
            expectEquals(TrackLayout::compute({900}, p).getHeight(0), 500);
            expectEquals(TrackLayout::compute({10}, p).getHeight(0), 40);
        }

        beginTest("Several tracks stack at their own heights with a drop area below");
        {
            const auto l = TrackLayout::compute({0, 150, 10}, p);
            expectEquals(l.getTop(0), 0);
            expectEquals(l.getHeight(0), 100);
            expectEquals(l.getTop(1), 100);
            expectEquals(l.getHeight(1), 150);
            expectEquals(l.getTop(2), 250);
            expectEquals(l.getHeight(2), 40); // minimum
            expectEquals(l.tracksHeight, 290);
            expectEquals(l.contentHeight, 500); // fills the view
            expectEquals(l.maxScroll(500), 0);

            const auto tall = TrackLayout::compute({300, 300}, p);
            expectEquals(tall.contentHeight, 640); // tracks + drop area
            expectEquals(tall.maxScroll(500), 140);
        }

        beginTest("Hit testing");
        {
            const auto l = TrackLayout::compute({0, 0, 0}, p);
            expect(l.trackAt(0) == 0);
            expect(l.trackAt(99) == 0);
            expect(l.trackAt(100) == 1);
            expect(l.trackAt(299) == 2);
            expect(!l.trackAt(300).has_value());
            expect(!l.trackAt(-1).has_value());
            expectEquals(l.nearestTrack(-20), 0);
            expectEquals(l.nearestTrack(450), 2);
        }

        beginTest("Dropping a file onto a track inserts below it; below the tracks appends");
        {
            const auto l = TrackLayout::compute({0, 0, 0}, p);
            expectEquals(l.dropInsertIndex(50), 1);
            expectEquals(l.dropInsertIndex(150), 2);
            expectEquals(l.dropInsertIndex(250), 3);
            expectEquals(l.dropInsertIndex(400), 3);
            expectEquals(l.insertLineY(1), 100);
            expectEquals(l.insertLineY(3), 300);
        }

        beginTest("Reordering a header lands it past the midpoints above the pointer");
        {
            const auto l = TrackLayout::compute({0, 0, 0}, p);
            expectEquals(l.reorderIndex(0, 10), 0);
            expectEquals(l.reorderIndex(0, 160), 1); // past track 1's midpoint (150)
            expectEquals(l.reorderIndex(0, 260), 2); // past track 2's midpoint (250)
            expectEquals(l.reorderIndex(2, 40), 0);  // above track 0's midpoint (50)
            expectEquals(l.reorderIndex(2, 60), 1);
            expectEquals(l.reorderIndex(1, 400), 2);
        }
    }
};

static TrackLayoutTests trackLayoutTests;

} // namespace gedit::ui
