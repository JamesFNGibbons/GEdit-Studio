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

#include "Model/WarpMarkers.h"

#include "../Detail/DriftingClicks.h"
#include "Model/Edit.h"

#include <cmath>
#include <vector>

namespace gedit::model
{

/** Warp markers (issue #34): their invariants, the piecewise mapping both ways, Edit's marker
    operations and their undo, and auto-warp locking a drifting recording to the grid. */
class WarpMarkersTests : public juce::UnitTest
{
public:
    WarpMarkersTests() : juce::UnitTest("WarpMarkers", "GEdit") {}

    void expectNear(double actual, double expected, const juce::String& message = {})
    {
        expectWithinAbsoluteError(actual, expected, 1.0e-9, message);
    }

    static juce::File tempFile(const juce::String& name)
    {
        return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
    }

    /** An edit of one 20 s file at 120 BPM (bar 1 at 0 s), its clip warped: beat b plays source b / 2. */
    static juce::Uuid makeWarpedEdit(Edit& e)
    {
        e.addTrackWithFile(tempFile("warp-markers.wav"), 20.0, BeatGrid(120.0, 0.0, 4));
        const auto id = e.getTracks().front().clips.front().id;
        e.setClipWarp(id, true);
        return id;
    }

    void runTest() override
    {
        beginTest("A valid list is strictly increasing in both dimensions");
        {
            expect(WarpMarkers::isValid({}));
            expect(WarpMarkers::isValid({{1.0, 2.0}, {2.0, 4.0}}));
            expect(!WarpMarkers::isValid({{2.0, 4.0}, {1.0, 2.0}}));   // out of order
            expect(!WarpMarkers::isValid({{1.0, 2.0}, {2.0, 2.0}}));   // a beat doesn't move on
            expect(!WarpMarkers::isValid({{1.0, 2.0}, {1.001, 3.0}})); // closer than the gap
            expect(!WarpMarkers::isValid({{1.0, 2.0}, {2.0, 1.0}}));   // the beat line runs backwards

            const auto cleaned = WarpMarkers::sanitised({{3.0, 6.0}, {1.0, 2.0}, {2.0, 1.5}, {2.5, 5.0}});
            expect(WarpMarkers::isValid(cleaned));
            expectEquals(cleaned.size(), static_cast<size_t>(3));
            expectNear(cleaned[1].sourceSeconds, 2.5);
        }

        beginTest("Inserting a marker that would cross or touch a neighbour is rejected");
        {
            std::vector<WarpMarker> markers{{1.0, 2.0}, {3.0, 6.0}};
            const auto index = WarpMarkers::insert(markers, {2.0, 4.0});
            expect(index.has_value() && *index == 1);
            expect(!WarpMarkers::insert(markers, {2.5, 3.0}).has_value());   // between in time, before in beats
            expect(!WarpMarkers::insert(markers, {2.001, 5.0}).has_value()); // too close in time
            expect(!WarpMarkers::insert(markers, {0.5, 2.0}).has_value());   // on a neighbour's beat
            expectEquals(markers.size(), static_cast<size_t>(3));
            expect(WarpMarkers::isValid(markers));

            const auto source = WarpMarkers::sourceLimits(markers, 1);
            expectNear(source.lowest, 1.0 + WarpMarkers::minGapSeconds);
            expectNear(source.highest, 3.0 - WarpMarkers::minGapSeconds);
            const auto beats = WarpMarkers::beatLimits(markers, 1);
            expectNear(beats.clamp(100.0), 6.0 - WarpMarkers::minGapBeats);
            expectNear(beats.clamp(-100.0), 2.0 + WarpMarkers::minGapBeats);
            expectNear(WarpMarkers::sourceLimits(markers, 0).lowest, 0.0);
        }

        beginTest("The piecewise mapping goes both ways, inside and outside the markers");
        {
            const ClipTiming timing(BeatGrid(120.0));
            Clip c;
            c.warp = true;
            c.sourceBpm = 100.0; // 0.6 s a beat outside the markers
            c.sourceStartSeconds = 2.0;
            c.sourceEndSeconds = 30.0;
            c.timelineStartBeats = 4.0;
            c.warpMarkers = {{4.0, 8.0}, {7.0, 14.0}, {12.0, 18.0}, {20.0, 34.0}};

            for (double s = 0.0; s < 40.0; s += 0.37)
                expectWithinAbsoluteError(timing.beatToSourceSeconds(c, timing.sourceSecondsToBeat(c, s)), s, 1.0e-9);
            for (double b = -10.0; b < 80.0; b += 0.53)
                expectWithinAbsoluteError(timing.sourceSecondsToBeat(c, timing.beatToSourceSeconds(c, b)), b, 1.0e-9);

            // Between markers: linear. Before the first and after the last: the source's own tempo.
            const auto at4 = timing.sourceSecondsToBeat(c, 4.0);
            expectNear(timing.sourceSecondsToBeat(c, 5.5) - at4, 3.0); // halfway from beat 8 to 14
            expectNear(timing.sourceSecondsToBeat(c, 9.5) - at4, 8.0); // halfway from beat 14 to 18
            expectNear(timing.sourceSecondsToBeat(c, 26.0) - at4, 26.0 + 6.0 / 0.6);
            expectNear(at4 - timing.sourceSecondsToBeat(c, 2.0), 2.0 / 0.6);
            expectNear(timing.sourceSecondsToBeat(c, 2.0), 4.0); // the clip start plays at its timeline start
        }

        beginTest("Adding a marker keeps the sound and anchors the clip's edges");
        {
            Edit e;
            const auto id = makeWarpedEdit(e);
            const auto before = e.getClipTiming().sourceSecondsToBeat(*e.findClip(id), 5.0);

            const auto index = e.addWarpMarker(id, 5.0);
            expect(index.has_value() && *index == 1);
            const auto* c = e.findClip(id);
            expectEquals(c->warpMarkers.size(), static_cast<size_t>(3));
            expectNear(c->warpMarkers.front().sourceSeconds, c->sourceStartSeconds);
            expectNear(c->warpMarkers.back().sourceSeconds, c->sourceEndSeconds);
            expectNear(e.getClipTiming().sourceSecondsToBeat(*c, 5.0), before);
            expect(WarpMarkers::isValid(c->warpMarkers));

            expect(!e.addWarpMarker(id, 5.001).has_value(), "too close to a marker");
            expectEquals(e.findClip(id)->warpMarkers.size(), static_cast<size_t>(3));

            // An unwarped clip takes no markers.
            e.setClipWarp(id, false);
            expect(!e.addWarpMarker(id, 8.0).has_value());
        }

        beginTest("Dragging a marker's beat stretches the audio either side; its neighbours stay");
        {
            Edit e;
            const auto id = makeWarpedEdit(e);
            const auto start = e.findClip(id)->timelineStartBeats;
            e.addWarpMarker(id, 5.0); // anchors at 0 and 20 s; 5 s plays on beat start + 10
            const auto end = e.getClipEndBeats(*e.findClip(id));

            e.moveWarpMarkerToBeat(id, 1, start + 12.0);
            const auto* c = e.findClip(id);
            expectNear(e.sourceSecondsToClipBeat(*c, 5.0), start + 12.0);
            expectNear(e.getClipEndBeats(*c), end);                      // the end anchor stays
            expectNear(e.sourceSecondsToClipBeat(*c, 2.5), start + 6.0); // stretched before the marker
            expectNear(e.getClipTiming().playbackRateAt(*c, start + 1.0), 10.0 / 12.0);

            // It stops short of its neighbour.
            e.moveWarpMarkerToBeat(id, 1, start + 100.0);
            c = e.findClip(id);
            expect(WarpMarkers::isValid(c->warpMarkers));
            expectNear(c->warpMarkers[1].beat, c->warpMarkers[2].beat - WarpMarkers::minGapBeats);

            // The anchor on the clip start is pinned by it.
            const auto firstBeat = c->warpMarkers[0].beat;
            e.moveWarpMarkerToBeat(id, 0, start + 3.0);
            expectNear(e.findClip(id)->warpMarkers[0].beat, firstBeat);
        }

        beginTest("Alt-dragging moves the source under a marker, between its neighbours");
        {
            Edit e;
            const auto id = makeWarpedEdit(e);
            e.addWarpMarker(id, 5.0);
            const auto beat = e.findClip(id)->warpMarkers[1].beat;

            e.moveWarpMarkerSource(id, 1, 6.0);
            expectNear(e.findClip(id)->warpMarkers[1].sourceSeconds, 6.0);
            expectNear(e.findClip(id)->warpMarkers[1].beat, beat);

            e.moveWarpMarkerSource(id, 1, 50.0);
            expectNear(e.findClip(id)->warpMarkers[1].sourceSeconds, 20.0 - WarpMarkers::minGapSeconds);
            e.moveWarpMarkerSource(id, 1, -3.0);
            expectNear(e.findClip(id)->warpMarkers[1].sourceSeconds, WarpMarkers::minGapSeconds);
            expect(WarpMarkers::isValid(e.findClip(id)->warpMarkers));
        }

        beginTest("Marker operations are undoable, and a drag is one undo step");
        {
            Edit e;
            const auto id = makeWarpedEdit(e);
            const auto start = e.findClip(id)->timelineStartBeats;
            e.addWarpMarker(id, 5.0);
            e.addWarpMarker(id, 10.0);
            expectEquals(e.findClip(id)->warpMarkers.size(), static_cast<size_t>(4));

            const auto beforeDrag = e.findClip(id)->warpMarkers;
            e.beginGesture("Move Warp Marker");
            for (int step = 1; step <= 10; ++step)
                e.moveWarpMarkerToBeat(id, 1, start + 10.0 + 0.2 * step);
            e.endGesture();
            expectNear(e.sourceSecondsToClipBeat(*e.findClip(id), 5.0), start + 12.0);
            e.undo();
            expect(e.findClip(id)->warpMarkers == beforeDrag, "one undo reverts the whole drag");
            e.redo();
            expectNear(e.sourceSecondsToClipBeat(*e.findClip(id), 5.0), start + 12.0);

            e.removeWarpMarker(id, 2);
            expectEquals(e.findClip(id)->warpMarkers.size(), static_cast<size_t>(3));
            e.clearWarpMarkers(id);
            expect(e.findClip(id)->warpMarkers.empty());
            e.undo();
            expectEquals(e.findClip(id)->warpMarkers.size(), static_cast<size_t>(3));
            e.undo();
            expectEquals(e.findClip(id)->warpMarkers.size(), static_cast<size_t>(4));
            e.undo(); // the drag
            e.undo(); // the second marker
            expectEquals(e.findClip(id)->warpMarkers.size(), static_cast<size_t>(3));
            e.undo(); // the first marker and its anchors
            expect(e.findClip(id)->warpMarkers.empty());
        }

        beginTest("Auto-warp locks a drifting live recording (118 to 122 BPM) to the grid");
        {
            const auto clicks = test::driftingClickTimes(); // 129 clicks from 0.5 s
            for (const int every : {4, 1})
            {
                Edit e;
                e.addTrackWithFile(tempFile("drift.wav"), clicks.back() + 2.0, BeatGrid(120.0, 0.5, 4));
                const auto id = e.getTracks().front().clips.front().id;
                const auto placed = e.autoWarpClip(id, clicks, every);
                expect(placed > 2, "markers placed");

                const auto* c = e.findClip(id);
                expect(c->warp);
                expect(WarpMarkers::isValid(c->warpMarkers));
                const auto timing = e.getClipTiming();
                const auto secondsPerBeat = e.secondsPerBeat();
                const auto first = timing.sourceSecondsToBeat(*c, clicks.front());
                expectWithinAbsoluteError(first, std::round(first), 0.002 / secondsPerBeat);

                double worst = 0.0;
                for (size_t n = 0; n < clicks.size(); ++n)
                {
                    const auto beat = timing.sourceSecondsToBeat(*c, clicks[n]);
                    const auto grid = std::round(first) + static_cast<double>(n);
                    worst = juce::jmax(worst, std::abs(beat - grid) * secondsPerBeat);
                }
                expectLessThan(worst, 0.002,
                               "every click within 2 ms of its beat (marker every " + juce::String(every) + " beats)");

                e.undo();
                expect(e.findClip(id)->warpMarkers.empty(), "auto-warp is one undo step");
            }
        }

        beginTest("Auto-warp counts across a missed beat");
        {
            auto clicks = test::driftingClickTimes();
            clicks.erase(clicks.begin() + 10); // the detector missed beat 10
            const auto markers = WarpMarkers::markersFromBeats(clicks, {4, 0.5, 0.5}, 0.0);
            expect(WarpMarkers::isValid(markers));
            expectEquals(markers.size(), static_cast<size_t>(33)); // beats 0, 4, ... 128
            expectNear(markers[3].beat, 12.0);
            expectNear(markers[3].sourceSeconds, clicks[11]); // beat 12 is the 12th detection now
        }
    }
};

static WarpMarkersTests warpMarkersTests;

} // namespace gedit::model
