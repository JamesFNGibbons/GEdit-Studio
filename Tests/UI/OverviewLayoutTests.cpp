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

#include "UI/Overview/OverviewLayout.h"

namespace gedit::ui
{

class OverviewLayoutTests : public juce::UnitTest
{
public:
    OverviewLayoutTests() : juce::UnitTest("OverviewLayout", "GEdit") {}

    void runTest() override
    {
        using Line = OverviewLayout::Line;

        beginTest("Beats map linearly across the whole width");
        {
            const OverviewLayout layout{64.0, 640.0, 4};
            expectEquals(layout.getPixelsPerBeat(), 10.0);
            expectEquals(layout.beatToX(16.0), 160.0);
            expectEquals(layout.xToBeat(320.0), 32.0);
            expectEquals(layout.xToBeat(-5.0), 0.0);
            expectEquals(layout.xToBeat(1000.0), 64.0);
            expect(OverviewLayout{}.isEmpty());
            expectEquals(OverviewLayout{}.xToBeat(10.0), 0.0);
        }

        beginTest("Phrase lines: every 4, 8 and 16 bars, counted from bar 1");
        {
            expect(OverviewLayout::lineAt(0, 4) == Line::phrase16);
            expect(OverviewLayout::lineAt(1, 4) == Line::beat);
            expect(OverviewLayout::lineAt(4, 4) == Line::bar);
            expect(OverviewLayout::lineAt(16, 4) == Line::phrase4);
            expect(OverviewLayout::lineAt(32, 4) == Line::phrase8);
            expect(OverviewLayout::lineAt(48, 4) == Line::phrase4);
            expect(OverviewLayout::lineAt(64, 4) == Line::phrase16);
            expect(OverviewLayout::lineAt(9, 3) == Line::bar);
            expect(OverviewLayout::lineAt(3 * 16, 3) == Line::phrase16);
        }

        beginTest("Dense grids thin out: beats first, then bars down to phrases");
        {
            // 10 px per beat: everything shows.
            const OverviewLayout roomy{64.0, 640.0, 4};
            expect(roomy.showsBeats());
            expectEquals(roomy.getBarStep(), 1);
            expect(roomy.visibleLineAt(5) == Line::beat);

            // 2 px per beat (8 px per bar): bars but no beats.
            const OverviewLayout bars{320.0, 640.0, 4};
            expect(!bars.showsBeats());
            expectEquals(bars.getBarStep(), 1);
            expect(bars.visibleLineAt(5) == Line::none);
            expect(bars.visibleLineAt(4) == Line::bar);

            // A 10-minute house track (1280 beats) on a 1400 px strip: ~4.4 px per bar, so phrases only.
            const OverviewLayout track{1280.0, 1400.0, 4};
            expectEquals(track.getBarStep(), 4);
            expect(track.visibleLineAt(4) == Line::none);
            expect(track.visibleLineAt(16) == Line::phrase4);
            expect(track.visibleLineAt(64) == Line::phrase16);

            // Very long: steps double until lines are far enough apart.
            const OverviewLayout huge{40000.0, 800.0, 4};
            const auto step = huge.getBarStep();
            expect(step >= 4 && (step & (step - 1)) == 0);
            expect(huge.getPixelsPerBeat() * 4 * step >= OverviewLayout::minLineSpacing);
            expect(huge.getPixelsPerBeat() * 4 * (step / 2) < OverviewLayout::minLineSpacing);
        }

        beginTest("The shown timeline rounds up to whole bars");
        {
            expectEquals(OverviewLayout::totalBeatsFor(0.0, 4), 4.0);
            expectEquals(OverviewLayout::totalBeatsFor(13.0, 4), 16.0);
            expectEquals(OverviewLayout::totalBeatsFor(16.0, 4), 16.0);
            expectEquals(OverviewLayout::totalBeatsFor(16.0000000001, 4), 16.0);
            expectEquals(OverviewLayout::totalBeatsFor(7.0, 3), 9.0);
        }

        beginTest("Zoomed in: the view maps its own range across the width and stays on the timeline");
        {
            OverviewLayout layout;
            layout.totalBeats = 256.0;
            layout.width = 800.0;
            expect(!layout.isZoomed());

            layout.viewStart = 64.0;
            layout.viewLength = 32.0;
            expect(layout.isZoomed());
            expectEquals(layout.getPixelsPerBeat(), 25.0);
            expectEquals(layout.beatToX(64.0), 0.0);
            expectEquals(layout.beatToX(96.0), 800.0);
            expectEquals(layout.xToBeat(400.0), 80.0);
            expect(layout.showsBeats());

            // Past the end: the view is pulled back so it ends at the last beat.
            layout.viewStart = 250.0;
            expectEquals(layout.getShownStart(), 224.0);
            expectEquals(layout.beatToX(256.0), 800.0);

            // Zoomed out further than the timeline: everything is shown.
            layout.viewStart = 10.0;
            layout.viewLength = 1000.0;
            expect(!layout.isZoomed());
            expectEquals(layout.getShownStart(), 0.0);
            expectEquals(layout.beatToX(256.0), 800.0);
        }
    }
};

static OverviewLayoutTests overviewLayoutTests;

} // namespace gedit::ui
