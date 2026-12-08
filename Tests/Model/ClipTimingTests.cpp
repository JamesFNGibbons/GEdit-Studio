/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "Model/ClipTiming.h"
#include "Model/Edit.h"

namespace gedit::model
{

class ClipTimingTests : public juce::UnitTest
{
public:
    ClipTimingTests() : juce::UnitTest("ClipTiming", "GEdit") {}

    void expectNear(double actual, double expected) { expectWithinAbsoluteError(actual, expected, 1e-9); }

    // 120 BPM (0.5 s per beat); the clip plays source 10..30 s from beat 8, so it is 40 beats long.
    static Clip makeClip()
    {
        Clip c;
        c.sourceStartSeconds = 10.0;
        c.sourceEndSeconds = 30.0;
        c.timelineStartBeats = 8.0;
        return c;
    }

    void runTest() override
    {
        beginTest("Length, end and rate follow the project tempo");
        {
            const ClipTiming timing(BeatGrid(120.0));
            const auto c = makeClip();
            expectNear(timing.sourceSecondsPerBeat(c), 0.5);
            expectNear(timing.playbackRate(c), 1.0);
            expectNear(timing.lengthBeats(c), 40.0);
            expectNear(timing.endBeats(c), 48.0);
            expectNear(timing.sourceSecondsToBeats(c, 3.0), 6.0);
            expectNear(timing.beatsToSourceSeconds(c, 6.0), 3.0);

            // Clips play at source speed: at 60 BPM the same audio covers half as many beats.
            const ClipTiming slow(BeatGrid(60.0));
            expectNear(slow.lengthBeats(c), 20.0);
            expectNear(slow.playbackRate(c), 1.0);
        }

        beginTest("Beats and source positions map both ways, past the clip's edges too");
        {
            const ClipTiming timing(BeatGrid(120.0));
            const auto c = makeClip();
            expectNear(timing.beatToSourceSeconds(c, 8.0), 10.0);
            expectNear(timing.beatToSourceSeconds(c, 12.0), 12.0);
            expectNear(timing.beatToSourceSeconds(c, 48.0), 30.0);
            expectNear(timing.beatToSourceSeconds(c, 0.0), 6.0); // before the clip
            expectNear(timing.sourceSecondsToBeat(c, 20.0), 28.0);
            expectNear(timing.sourceSecondsToBeat(c, 0.0), -12.0); // the source's start, before beat 0
            for (const auto beat : {-3.0, 8.0, 17.25, 48.0, 60.5})
                expectNear(timing.sourceSecondsToBeat(c, timing.beatToSourceSeconds(c, beat)), beat);
        }

        beginTest("Trimming the start keeps the audio in place, within the source and the timeline");
        {
            const ClipTiming timing(BeatGrid(120.0));
            const auto c = makeClip();

            auto t = timing.withStartTrimmed(c, 12.0);
            expectNear(t.timelineStartBeats, 12.0);
            expectNear(t.sourceStartSeconds, 12.0);
            expectNear(timing.endBeats(t), 48.0);

            // The source starts 12 beats before beat 0: the edge stops at beat 0.
            t = timing.withStartTrimmed(c, -5.0);
            expectNear(t.timelineStartBeats, 0.0);
            expectNear(t.sourceStartSeconds, 6.0);

            t = timing.withStartTrimmed(c, 100.0);
            expectNear(timing.lengthBeats(t), ClipTiming::minLengthBeats);
        }

        beginTest("Trimming the end stops at the end of the source and the minimum length");
        {
            const ClipTiming timing(BeatGrid(120.0));
            const auto c = makeClip();

            auto t = timing.withEndTrimmed(c, 40.0, 35.0);
            expectNear(t.sourceEndSeconds, 26.0);
            expectNear(timing.endBeats(t), 40.0);

            t = timing.withEndTrimmed(c, 1000.0, 35.0); // the source ends at 35 s = beat 58
            expectNear(t.sourceEndSeconds, 35.0);
            expectNear(timing.endBeats(t), 58.0);

            t = timing.withEndTrimmed(c, 0.0, 35.0);
            expectNear(timing.lengthBeats(t), ClipTiming::minLengthBeats);
            expectNear(t.sourceStartSeconds, 10.0);
        }

        beginTest("Edit's shortcuts use the project grid");
        {
            Edit e;
            e.addTrackWithFile(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("t.wav"), 60.0,
                               BeatGrid(100.0, 0.0, 4));
            e.splitAt(10.0);
            const auto& c = e.getClips()[1];
            const auto timing = e.getClipTiming();
            expect(timing.getProjectGrid() == e.getBeatGrid());
            expectNear(e.clipSourceSecondsPerBeat(c), 0.6);
            expectNear(e.getClipLengthBeats(c), timing.lengthBeats(c));
            expectNear(e.getClipEndBeats(c), 100.0);
            expectNear(e.clipBeatToSourceSeconds(c, 20.0), 12.0);
            expectNear(e.sourceSecondsToClipBeat(c, 12.0), 20.0);
            expectNear(e.getClipRange(c).start, 10.0);
            expectNear(e.getClipRange(c).end, 100.0);
            expectNear(e.getFadeBeats(c, FadeEdge::in), 0.0);
        }
    }
};

static ClipTimingTests clipTimingTests;

/** The project grid and each source's own tempo are stored apart. */
class ProjectGridTests : public juce::UnitTest
{
public:
    ProjectGridTests() : juce::UnitTest("ProjectGrid", "GEdit") {}

    void expectNear(double actual, double expected) { expectWithinAbsoluteError(actual, expected, 1e-9); }

    static juce::File tempFile(const juce::String& name)
    {
        return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
    }

    void runTest() override
    {
        beginTest("A file of unknown tempo plays on the project grid without taking its values");
        {
            Edit e;
            e.setSource(tempFile("a.wav"), 60.0);
            expectNear(e.getPrimarySource()->bpm, 0.0); // unknown
            expect(e.getSourceGrid(*e.getPrimarySource()) == e.getBeatGrid());

            e.setBeatGrid(BeatGrid(126.0, 0.25, 4));
            expectNear(e.getPrimarySource()->bpm, 0.0);
            expectNear(e.getPrimarySource()->firstBeatSeconds, 0.0);
            expect(e.getSourceGrid(*e.getPrimarySource()) == e.getBeatGrid());

            // A second file of unknown tempo keeps its own bar 1.
            e.addTrackWithFile(tempFile("b.wav"), 30.0);
            const auto& second = e.getSources()[1];
            expect(e.getSourceGrid(second) == BeatGrid(126.0, 0.0, 4));
        }

        beginTest("Changing the project tempo leaves the first file's tempo alone");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(124.0, 0.4, 4));
            expectNear(e.getBeatGrid().getBpm(), 124.0); // the first file's tempo becomes the project's
            expectNear(e.getPrimarySource()->bpm, 124.0);

            e.setBpm(128.0);
            expectNear(e.getBeatGrid().getBpm(), 128.0);
            expectNear(e.getPrimarySource()->bpm, 124.0);
            expectNear(e.getPrimarySource()->firstBeatSeconds, 0.4);

            // The untouched clip is laid out as before: bar 1 on beat 0, playing at source speed.
            const auto& c = e.getClips().front();
            expectNear(c.sourceStartSeconds, 0.4);
            expectNear(c.timelineStartBeats, 0.0);
            expectNear(e.getClipLengthBeats(c), 59.6 / (60.0 / 128.0));

            e.undo();
            expectNear(e.getBeatGrid().getBpm(), 124.0);
            expectNear(e.getPrimarySource()->bpm, 124.0);
        }

        beginTest("Edited clips keep their place in seconds when the project tempo changes");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(120.0, 0.0, 4));
            e.addTrackWithFile(tempFile("b.wav"), 30.0, BeatGrid(90.0, 0.2, 4), 8.0);
            e.splitAt(16.0);
            const auto before = e.getProjectState();

            e.setBpm(60.0);
            const auto after = e.getProjectState();
            expect(after.sources == before.sources);
            for (size_t t = 0; t < after.tracks.size(); ++t)
                for (size_t i = 0; i < after.tracks[t].clips.size(); ++i)
                    expectNear(after.tracks[t].clips[i].timelineStartBeats,
                               before.tracks[t].clips[i].timelineStartBeats * 0.5);
        }

        beginTest("Changing a file's tempo leaves the project tempo alone once they differ");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(124.0, 0.4, 4));
            e.addTrackWithFile(tempFile("b.wav"), 30.0, BeatGrid(124.0, 0.0, 4));
            const auto first = e.getSources()[0].id;
            const auto second = e.getSources()[1].id;

            e.setSourceGrid(second, 126.0, 0.1);
            expectNear(e.getSources()[1].bpm, 126.0);
            expect(e.getBeatGrid() == BeatGrid(124.0, 0.4, 4));

            e.setBpm(128.0);
            e.setSourceGrid(first, 62.0, 0.4); // e.g. halving a wrong detection
            expectNear(e.getSources()[0].bpm, 62.0);
            expectNear(e.getBeatGrid().getBpm(), 128.0);
        }

        beginTest("While the project has the first file's grid, setting that file's grid sets the project's");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(124.0, 0.4, 4));
            const auto first = e.getSources()[0].id;

            e.setSourceGrid(first, 125.0, 0.45);
            expect(e.getBeatGrid() == BeatGrid(125.0, 0.45, 4));
            expectNear(e.getSources()[0].bpm, 125.0);
            expectNear(e.getSources()[0].firstBeatSeconds, 0.45);
            expectNear(e.getClips().front().sourceStartSeconds, 0.45); // laid out again from the new bar 1

            e.undo(); // one step
            expect(e.getBeatGrid() == BeatGrid(124.0, 0.4, 4));
            expectNear(e.getSources()[0].bpm, 124.0);

            // A first file of unknown tempo is on the project grid, so it takes the project along too.
            Edit unknown;
            unknown.setSource(tempFile("a.wav"), 60.0);
            unknown.setSourceGrid(unknown.getSources()[0].id, 131.0, 0.3);
            expect(unknown.getBeatGrid() == BeatGrid(131.0, 0.3, 4));
            expectNear(unknown.getSources()[0].bpm, 131.0);
        }
    }
};

static ProjectGridTests projectGridTests;

/** Warped clips (issue #32): time-stretched to the project tempo, through a warp map. */
class WarpTests : public juce::UnitTest
{
public:
    WarpTests() : juce::UnitTest("ClipWarp", "GEdit") {}

    void expectNear(double actual, double expected) { expectWithinAbsoluteError(actual, expected, 1e-9); }

    static juce::File tempFile(const juce::String& name)
    {
        return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
    }

    // Source 10..30 s from beat 8.
    static Clip makeClip(bool warp, double sourceBpm)
    {
        Clip c;
        c.sourceStartSeconds = 10.0;
        c.sourceEndSeconds = 30.0;
        c.timelineStartBeats = 8.0;
        c.warp = warp;
        c.sourceBpm = sourceBpm;
        return c;
    }

    void runTest() override
    {
        beginTest("A warped clip plays one beat of its source per timeline beat");
        {
            const ClipTiming timing(BeatGrid(120.0));
            const auto c = makeClip(true, 100.0); // 0.6 s per source beat
            expect(ClipTiming::isWarped(c));
            expectNear(timing.sourceSecondsPerBeat(c), 0.6);
            expectNear(timing.playbackRate(c), 1.2); // 120 / 100
            expectNear(timing.lengthBeats(c), 20.0 / 0.6);
            expectNear(timing.beatToSourceSeconds(c, 18.0), 16.0);
            expectNear(timing.sourceSecondsToBeat(c, 16.0), 18.0);
            for (const auto beat : {-3.0, 8.0, 17.25, 48.0})
                expectNear(timing.sourceSecondsToBeat(c, timing.beatToSourceSeconds(c, beat)), beat);

            // The same clip at another tempo has the same length in beats, at another rate.
            const ClipTiming fast(BeatGrid(150.0));
            expectNear(fast.lengthBeats(c), 20.0 / 0.6);
            expectNear(fast.playbackRate(c), 1.5);

            // Unwarped, or warped with no known tempo: source speed, as before.
            expectNear(timing.lengthBeats(makeClip(false, 100.0)), 40.0);
            expect(!ClipTiming::isWarped(makeClip(true, 0.0)));
            expectNear(timing.lengthBeats(makeClip(true, 0.0)), 40.0);
            expectNear(timing.playbackRate(makeClip(true, 0.0)), 1.0);
        }

        beginTest("Warp markers make the mapping piecewise linear");
        {
            const ClipTiming timing(BeatGrid(120.0));
            auto c = makeClip(true, 120.0);
            c.sourceEndSeconds = 20.0;
            // 10 beats over 4 s (0.4 s a beat), then 10 beats over 6 s (0.6 s a beat).
            c.warpMarkers = {{10.0, 20.0}, {14.0, 30.0}, {20.0, 40.0}};

            expectNear(timing.lengthBeats(c), 20.0);
            expectNear(timing.endBeats(c), 28.0);
            expectNear(timing.beatToSourceSeconds(c, 18.0), 14.0);
            expectNear(timing.sourceSecondsToBeat(c, 12.0), 13.0);
            expectNear(timing.beatToSourceSeconds(c, 23.0), 17.0);
            // Past the last anchor the source's own tempo carries on (0.5 s a beat).
            expectNear(timing.sourceSecondsToBeat(c, 22.0), 32.0);
            expectNear(timing.beatToSourceSeconds(c, 6.0), 9.0); // before the first anchor
            for (const auto beat : {2.0, 8.0, 12.5, 18.0, 27.0, 40.0})
                expectNear(timing.sourceSecondsToBeat(c, timing.beatToSourceSeconds(c, beat)), beat);

            expectNear(timing.playbackRateAt(c, 10.0), 0.8); // 0.4 s a beat at 0.5 s a beat
            expectNear(timing.playbackRateAt(c, 20.0), 1.2);

            std::vector<ClipTiming::Segment> segments;
            timing.forEachSegment(c, [&](const ClipTiming::Segment& s) { segments.push_back(s); });
            expectEquals(segments.size(), static_cast<size_t>(2));
            expectNear(segments[0].sourceStartSeconds, 10.0);
            expectNear(segments[0].sourceEndSeconds, 14.0);
            expectNear(segments[0].timelineStartBeats, 8.0);
            expectNear(segments[0].sourceSecondsPerBeat, 0.4);
            expectNear(segments[1].timelineStartBeats, 18.0);
            expectNear(segments[1].sourceSecondsPerBeat, 0.6);

            // Trimming keeps the audio where it is: the markers belong to the source, not the clip.
            const auto trimmed = timing.withStartTrimmed(c, 13.0);
            expectNear(trimmed.sourceStartSeconds, 12.0);
            expectNear(timing.endBeats(trimmed), 28.0);

            // Unwarped, the markers are ignored.
            c.warp = false;
            expectNear(timing.lengthBeats(c), 20.0);
            expectNear(timing.beatToSourceSeconds(c, 18.0), 15.0);
        }

        beginTest("Changing the project tempo keeps warped clips in sync, in beats");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(120.0, 0.0, 4));
            const auto second = e.addTrackWithFile(tempFile("b.wav"), 30.0, BeatGrid(90.0, 0.0, 4), 8.0);
            e.splitAt(16.0);
            const auto warpedId = e.findTrack(second)->clips.back().id;
            e.setClipWarp(warpedId, true);
            const auto* warped = e.findClip(warpedId);
            expect(warped->warp);
            expectNear(warped->sourceBpm, 90.0);
            expectNear(e.getClipLengthBeats(*warped), warped->getSourceLengthSeconds() / (60.0 / 90.0));

            const auto before = e.getProjectState();
            const auto start = warped->timelineStartBeats;
            const auto length = e.getClipLengthBeats(*warped);
            const auto unwarpedStart = e.getTracks()[0].clips[1].timelineStartBeats;

            e.setBpm(140.0);
            warped = e.findClip(warpedId);
            expectNear(warped->timelineStartBeats, start);
            expectNear(e.getClipLengthBeats(*warped), length);
            expectNear(e.getClipTiming().playbackRate(*warped), 140.0 / 90.0);
            // Unwarped clips keep their place in seconds.
            expectNear(e.getTracks()[0].clips[1].timelineStartBeats, unwarpedStart * 140.0 / 120.0);

            e.undo();
            expect(e.getProjectState() == before);
            e.undo();
            expect(!e.findClip(warpedId)->warp);
        }

        beginTest("A warped clip follows its source's tempo when that is corrected");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(120.0, 0.0, 4));
            const auto second = e.addTrackWithFile(tempFile("b.wav"), 30.0, BeatGrid(90.0, 0.0, 4), 8.0);
            e.splitAt(12.0, {second}); // edited, so it isn't laid out again
            const auto id = e.findTrack(second)->clips.back().id;
            e.setClipWarp(id, true);
            e.setSourceGrid(e.getSources()[1].id, 180.0, 0.0); // a doubled detection
            const auto* c = e.findClip(id);
            expectNear(c->sourceBpm, 180.0);
            expectNear(e.getClipLengthBeats(*c), c->getSourceLengthSeconds() / (60.0 / 180.0));
        }

        beginTest("Warping a clip that grows cuts it back at the next clip");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(120.0, 0.0, 4));
            const auto second = e.addTrackWithFile(tempFile("b.wav"), 30.0, BeatGrid(150.0, 0.0, 4), 8.0);
            const auto right = e.splitAt(16.0, {second}).getFirst();
            const auto left = e.findTrack(second)->clips.front().id;
            e.setClipWarp(left, true); // 150 BPM source: longer in beats at 120 BPM
            expectNear(e.getClipEndBeats(*e.findClip(left)), 16.0);
            expectNear(e.findClip(right)->timelineStartBeats, 16.0);
        }

        beginTest("Transpose, cents and formants are limited and undoable");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(120.0, 0.0, 4));
            const auto id = e.getClips().front().id;
            e.setClipTranspose(id, 30);
            expectEquals(e.findClip(id)->transposeSemitones, Clip::maxTransposeSemitones);
            e.setClipTranspose(id, -7);
            e.setClipCents(id, -80);
            e.setClipPreserveFormants(id, true);
            const auto* c = e.findClip(id);
            expectEquals(c->transposeSemitones, -7);
            expectEquals(c->cents, -Clip::maxCents);
            expect(c->preserveFormants);
            expect(c->isTransposed());
            expectNear(c->getTransposition(), -7.5);
            // A minor (8A) down 7 semitones is D minor; up 15 is C minor.
            expect(SourceKey{9, true}.transposedBy(-7) == SourceKey{2, true});
            expect(SourceKey{9, true}.transposedBy(15) == SourceKey{0, true});
            // Pitch doesn't change timing.
            expectNear(e.getClipLengthBeats(*c), 120.0);
            e.undo();
            e.undo();
            expectEquals(e.findClip(id)->cents, 0);
        }

        beginTest("Clips start unwarped and keep the source's tempo");
        {
            Edit e;
            e.addTrackWithFile(tempFile("a.wav"), 60.0, BeatGrid(124.0, 0.4, 4));
            const auto& c = e.getClips().front();
            expect(!c.warp);
            expectNear(c.sourceBpm, 124.0);
        }
    }
};

static WarpTests warpTests;

} // namespace gedit::model
