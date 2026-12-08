/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include "UI/Detail/WarpMarkerLayout.h"

#include <vector>

namespace gedit::ui
{

/** The sample editor's warp-marker maths (issue #34): the warped display axis and marker hit-testing. */
class WarpMarkerLayoutTests : public juce::UnitTest
{
public:
    WarpMarkerLayoutTests() : juce::UnitTest("WarpMarkerLayout", "GEdit") {}

    void runTest() override
    {
        const model::ClipTiming timing(model::BeatGrid(120.0));
        model::Clip clip;
        clip.sourceStartSeconds = 1.0;
        clip.sourceEndSeconds = 20.0;
        clip.sourceBpm = 120.0; // 0.5 s a beat

        beginTest("An unwarped clip, or one without markers, is drawn in source seconds");
        {
            for (const auto s : {0.0, 1.5, 7.25, 19.0})
            {
                expectWithinAbsoluteError(WarpMarkerLayout::toDisplay(&clip, timing, s), s, 1.0e-12);
                expectWithinAbsoluteError(WarpMarkerLayout::fromDisplay(&clip, timing, s), s, 1.0e-12);
            }
            expectWithinAbsoluteError(WarpMarkerLayout::toDisplay(nullptr, timing, 3.0), 3.0, 1.0e-12);

            auto warped = clip;
            warped.warp = true;
            expectWithinAbsoluteError(WarpMarkerLayout::toDisplay(&warped, timing, 7.25), 7.25, 1.0e-12);
        }

        beginTest("A warped clip is drawn through its markers: stretches widen and squeezes narrow");
        {
            auto warped = clip;
            warped.warp = true;
            // 2 s over 8 beats (stretched to twice as wide), then 4 s over 4 beats (squeezed to half).
            warped.warpMarkers = {{2.0, 4.0}, {4.0, 12.0}, {8.0, 16.0}};
            const auto width = [&](double from, double to)
            {
                return WarpMarkerLayout::toDisplay(&warped, timing, to) -
                       WarpMarkerLayout::toDisplay(&warped, timing, from);
            };
            expectWithinAbsoluteError(width(2.0, 4.0), 4.0, 1.0e-9);
            expectWithinAbsoluteError(width(4.0, 8.0), 2.0, 1.0e-9);
            expectWithinAbsoluteError(width(10.0, 12.0), 2.0, 1.0e-9); // after the last: the source's tempo
            for (double s = 0.0; s < 20.0; s += 0.7)
                expectWithinAbsoluteError(
                    WarpMarkerLayout::fromDisplay(&warped, timing, WarpMarkerLayout::toDisplay(&warped, timing, s)), s,
                    1.0e-9);
        }

        beginTest("A marker is grabbed within the tolerance, the nearest one first");
        {
            const std::vector<model::WarpMarker> markers{{1.0, 2.0}, {2.0, 4.0}, {2.04, 5.0}, {3.0, 6.0}};
            const auto toX = [](double seconds) { return static_cast<float>(seconds * 100.0); };
            const auto at = [&](float x) { return WarpMarkerLayout::markerNear(markers, toX, x, 5.0f); };

            expect(at(103.0f) == std::optional<std::size_t>(0));
            expect(at(296.0f) == std::optional<std::size_t>(3));
            expect(!at(250.0f).has_value());
            expect(!at(94.0f).has_value());
            expect(at(201.0f) == std::optional<std::size_t>(1)); // 200 is nearer than 204
            expect(at(203.0f) == std::optional<std::size_t>(2)); // 204 is nearer than 200
            expect(!WarpMarkerLayout::markerNear({}, toX, 100.0f, 5.0f).has_value());
        }

        beginTest("A new marker snaps to a nearby transient");
        {
            const std::vector<double> transients{0.5, 1.0, 1.52, 3.0};
            expectWithinAbsoluteError(WarpMarkerLayout::snapToTransient(1.49, transients, 0.05), 1.52, 1.0e-12);
            expectWithinAbsoluteError(WarpMarkerLayout::snapToTransient(1.03, transients, 0.05), 1.0, 1.0e-12);
            expectWithinAbsoluteError(WarpMarkerLayout::snapToTransient(2.2, transients, 0.05), 2.2, 1.0e-12);
            expectWithinAbsoluteError(WarpMarkerLayout::snapToTransient(1.27, transients, 0.3), 1.52, 1.0e-12);
            expectWithinAbsoluteError(WarpMarkerLayout::snapToTransient(4.0, {}, 1.0), 4.0, 1.0e-12);
        }
    }
};

static WarpMarkerLayoutTests warpMarkerLayoutTests;

} // namespace gedit::ui
