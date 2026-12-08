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

#include "Model/Edit.h"

#include <cmath>

namespace gedit::model
{

class EditTests : public juce::UnitTest
{
public:
    EditTests() : juce::UnitTest("Edit", "GEdit") {}

    // 120 BPM: 1 beat = 0.5 s, so a 60 s source is 120 beats long.
    static void load(Edit& e)
    {
        e.setSource(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("a.wav"), 60.0);
    }

    void expectNear(double actual, double expected) { expectWithinAbsoluteError(actual, expected, 1e-9); }

    void runTest() override
    {
        beginTest("Project state round-trips and tracks changes");
        {
            Edit e;
            load(e);
            e.setBpm(124.0);
            e.splitAt(8.0);
            const auto saved = e.getProjectState();

            Edit other;
            other.loadProjectState(saved);
            expect(other.getProjectState() == saved);
            expect(!other.getUndoManager().canUndo());
            expectEquals(other.getClips().size(), static_cast<size_t>(2));

            e.setClipGain(e.getClips().front().id, -3.0f);
            expect(!(e.getProjectState() == saved));
            e.undo();
            expect(e.getProjectState() == saved);
        }

        beginTest("Copying clips keeps the originals and overwrites the target");
        {
            Edit e;
            load(e);         // one clip, beats 0..120
            e.splitAt(16.0); // [0,16) [16,120)
            e.deleteClips({e.getClips()[1].id});
            const auto original = e.getClips().front();

            const auto copies = e.copyClips({original.id}, 32.0);
            expectEquals(copies.size(), 1);
            expectEquals(e.getClips().size(), static_cast<size_t>(2));
            expect(e.findClip(original.id) != nullptr);
            const auto* copy = e.findClip(copies.getFirst());
            expect(copy != nullptr && copy->id != original.id);
            expectNear(copy->timelineStartBeats, 32.0);
            expectNear(copy->sourceStartSeconds, original.sourceStartSeconds);

            // Copy onto itself, half overlapping: the original is cut back, not lost.
            e.copyClips({original.id}, 8.0);
            expectEquals(e.getClips().size(), static_cast<size_t>(3));
            expectNear(e.getClipLengthBeats(*e.findClip(original.id)), 8.0);

            e.undo();
            e.undo();
            expectEquals(e.getClips().size(), static_cast<size_t>(1));
        }

        beginTest("Copy time and paste overwrites; repeated paste appends");
        {
            Edit e;
            load(e); // one clip, beats 0..120, source 0..60 s
            const auto content = e.copyTime({8.0, 16.0});
            expectNear(content.lengthBeats, 8.0);
            expectEquals(content.clips.size(), static_cast<size_t>(1));
            expectNear(content.clips.front().clip.timelineStartBeats, 0.0);
            expectNear(content.clips.front().clip.sourceStartSeconds, 4.0);

            const auto first = e.paste(content, 32.0);
            expectEquals(first.size(), 1);
            // [0,32) original, [32,40) pasted (source 4..8 s), [40,120) original
            expectEquals(e.getClips().size(), static_cast<size_t>(3));
            const auto* p = e.findClip(first.getFirst());
            expect(p != nullptr);
            expectNear(p->timelineStartBeats, 32.0);
            expectNear(p->sourceStartSeconds, 4.0);

            e.paste(content, 40.0);
            expectEquals(e.getClips().size(), static_cast<size_t>(4));
            expectNear(e.getLengthBeats(), 120.0);

            e.undo();
            e.undo();
            expectEquals(e.getClips().size(), static_cast<size_t>(1));
        }

        beginTest("Copying clips keeps their spacing; empty content pastes nothing");
        {
            Edit e;
            load(e);
            e.splitAt(8.0);
            e.splitAt(16.0);
            e.deleteClips({e.getClips()[1].id}); // [0,8) gap [16,120)
            const auto content = e.copySelectedClips({e.getClips()[0].id, e.getClips()[1].id});
            expectNear(content.lengthBeats, 120.0);
            expectNear(content.clips[1].clip.timelineStartBeats, 16.0);

            const auto before = e.getProjectState();
            expect(e.paste({}, 4.0).isEmpty());
            expect(e.getProjectState() == before);
            expect(!e.getUndoManager().canRedo());
        }

        beginTest("A downbeat just before the file starts keeps the whole file");
        {
            Edit e;
            load(e);
            e.setBeatGrid(BeatGrid(120.0, -0.02, 4)); // an untouched clip is laid out again
            const auto& c = e.getClips().front();
            expectNear(c.sourceStartSeconds, 0.0);
            expectNear(c.timelineStartBeats, 0.04); // 20 ms after bar 1 at 0.5 s per beat
        }

        beginTest("Multitrack: adding files, tracks and undo");
        {
            Edit e;
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            const auto first = e.addTrackWithFile(tmp.getChildFile("inst.wav"), 60.0, BeatGrid(124.0, 0.4, 4));
            expect(!first.isNull());
            expectNear(e.getBeatGrid().getBpm(), 124.0); // the first file sets the project grid
            expectEquals(e.getSources().size(), static_cast<size_t>(1));

            // Second file at the same tempo, bar 1 three beats in: its bar 1 lands on a bar line.
            const auto spb = 60.0 / 124.0;
            const auto second =
                e.addTrackWithFile(tmp.getChildFile("vox.wav"), 30.0, BeatGrid(124.0, 3.0 * spb + 0.1, 4));
            expectEquals(e.getTracks().size(), static_cast<size_t>(2));
            const auto& vox = e.getTracks()[1].clips.front();
            const auto voxDownbeat = vox.timelineStartBeats + (3.0 * spb + 0.1 - vox.sourceStartSeconds) / spb;
            expectNear(std::fmod(voxDownbeat, 4.0), 0.0);
            expect(vox.sourceId == e.getSources()[1].id);
            expect(e.getTracks()[1].colour != e.getTracks()[0].colour);

            // Bar 1 placed explicitly (a drop at bar 3).
            e.addTrackWithFile(tmp.getChildFile("fx.wav"), 10.0, BeatGrid(124.0, 0.0, 4), 8.0);
            expectNear(e.getTracks()[2].clips.front().timelineStartBeats, 8.0);

            e.undo();
            expectEquals(e.getTracks().size(), static_cast<size_t>(2));
            e.removeTrack(second);
            expectEquals(e.getSources().size(), static_cast<size_t>(1)); // its file is no longer used
            e.undo();
            expectEquals(e.getSources().size(), static_cast<size_t>(2));
        }

        beginTest("Stems: tracks mirroring a track line up with it, below it, as one undo step");
        {
            Edit e;
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            const auto mix = e.addTrackWithFile(tmp.getChildFile("mix.wav"), 60.0, BeatGrid(124.0, 0.4, 4));
            const auto other = e.addTrackWithFile(tmp.getChildFile("fx.wav"), 10.0, BeatGrid(124.0, 0.0, 4));
            const auto split = e.splitAt(16.0, {mix});
            const auto right = split[0];
            e.setClipGain(right, -4.5f);
            e.setClipFade(right, FadeEdge::in, 0.25);
            e.moveClip(right, 20.0); // a gap, then the right part
            const auto before = e.getProjectState();
            const auto originalClips = e.findTrack(mix)->clips;
            const auto mixSource = *e.findSource(originalClips.front().sourceId);

            const auto stems = e.addTracksMirroring(mix, {{"Vocals", tmp.getChildFile("vox.wav"), 60.0},
                                                          {"Instrumental", tmp.getChildFile("inst.wav"), 60.0}});
            expectEquals(stems.size(), static_cast<size_t>(2));
            const auto& tracks = e.getTracks();
            expectEquals(tracks.size(), static_cast<size_t>(4));
            expect(tracks[0].id == mix);
            expect(tracks[1].id == stems[0] && tracks[1].name == "Vocals");
            expect(tracks[2].id == stems[1] && tracks[2].name == "Instrumental");
            expect(tracks[3].id == other);

            for (size_t t = 1; t <= 2; ++t)
            {
                const auto& clips = tracks[t].clips;
                expectEquals(clips.size(), originalClips.size());
                const auto* source = e.findSource(clips.front().sourceId);
                expect(source != nullptr && source->id != mixSource.id);
                expectNear(source->bpm, mixSource.bpm);
                expectNear(source->firstBeatSeconds, mixSource.firstBeatSeconds);
                for (size_t i = 0; i < clips.size(); ++i)
                {
                    const auto& a = originalClips[i];
                    const auto& b = clips[i];
                    expect(b.id != a.id && b.sourceId == source->id);
                    expectNear(b.timelineStartBeats, a.timelineStartBeats);
                    expectNear(b.sourceStartSeconds, a.sourceStartSeconds);
                    expectNear(b.sourceEndSeconds, a.sourceEndSeconds);
                    expectNear(e.getClipEndBeats(b), e.getClipEndBeats(a));
                    expect(b.fadeIn == a.fadeIn && b.fadeOut == a.fadeOut);
                    expectEquals(b.gainDb, a.gainDb);
                }
            }
            expect(tracks[0].clips == originalClips); // the original is untouched

            e.undo();
            expect(e.getProjectState() == before); // one step
            e.redo();
            expectEquals(e.getTracks().size(), static_cast<size_t>(4));

            expect(e.addTracksMirroring(juce::Uuid(), {{"Vocals", tmp.getChildFile("vox.wav"), 60.0}}).empty());
        }

        beginTest("Multitrack: time edits apply to every track; clips move between tracks");
        {
            Edit e;
            load(e); // track 0: beats 0..120
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            e.addTrackWithFile(tmp.getChildFile("b.wav"), 30.0, BeatGrid(120.0, 0.0, 4)); // track 1: 0..60

            e.deleteTime({8.0, 16.0});
            expectNear(e.getLengthBeats(), 112.0);
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(2));
            expectNear(e.getClipEndBeats(e.getTracks()[1].clips.back()), 52.0);

            const auto split = e.splitAt(4.0);
            expectEquals(split.size(), 2);

            // Move track 1's first clip up to track 0 (it overwrites what it lands on), then try to move
            // it past the last track: the offset is limited.
            const auto id = e.getTracks()[1].clips.front().id;
            e.moveClips({id}, 0.0, -1);
            expect(e.findTrackOfClip(id) == &e.getTracks()[0]);
            e.moveClips({id}, 0.0, 5);
            expect(e.findTrackOfClip(id) == &e.getTracks()[1]);
        }

        beginTest("Multitrack: split on some tracks only");
        {
            Edit e;
            load(e); // track 0: beats 0..120
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            e.addTrackWithFile(tmp.getChildFile("b.wav"), 30.0, BeatGrid(120.0, 0.0, 4)); // track 1: 0..60
            const auto track0 = e.getTracks()[0].id;
            const auto track1 = e.getTracks()[1].id;

            const auto right = e.splitAt(8.0, {track1});
            expectEquals(right.size(), 1);
            expect(e.findTrackOfClip(right.getFirst()) == &e.getTracks()[1]);
            expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(2));
            expectNear(e.getTracks()[1].clips[1].timelineStartBeats, 8.0);

            e.undo();
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));

            e.splitRange({16.0, 24.0}, {track0});
            expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(3));
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));

            // No tracks given: nothing splits; every track still splits with the plain overload.
            expect(e.splitAt(40.0, {}).isEmpty());
            expectEquals(e.splitAt(40.0).size(), 2);
        }

        beginTest("Multitrack: duplicating a range on one track leaves the others alone");
        {
            Edit e;
            load(e); // track 0: beats 0..120
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            e.addTrackWithFile(tmp.getChildFile("b.wav"), 30.0, BeatGrid(120.0, 0.0, 4)); // track 1: 0..60
            const auto track1 = e.getTracks()[1].id;
            const auto before = e.getTracks()[0].clips;

            // The copy overwrites beats 16..32 of track 1; nothing after it moves.
            const auto copies = e.duplicateRange({0.0, 16.0}, {track1});
            expectEquals(copies.size(), 1);
            const auto& clips = e.getTracks()[1].clips;
            expectEquals(clips.size(), static_cast<size_t>(3));
            expect(e.findTrackOfClip(copies.getFirst()) == &e.getTracks()[1]);
            expectNear(clips[1].timelineStartBeats, 16.0);
            expectNear(clips[1].sourceStartSeconds, 0.0);
            expectNear(clips[2].timelineStartBeats, 32.0);
            expectNear(clips[2].sourceStartSeconds, 16.0);
            expectNear(e.getClipEndBeats(clips[2]), 60.0);

            // Track 0 is untouched.
            expectEquals(e.getTracks()[0].clips.size(), before.size());
            expectNear(e.getTracks()[0].clips[0].timelineStartBeats, before[0].timelineStartBeats);
            expectNear(e.getClipEndBeats(e.getTracks()[0].clips[0]), 120.0);

            e.undo();
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));

            // No tracks or an empty range: nothing changes.
            expect(e.duplicateRange({0.0, 16.0}, {}).isEmpty());
            expect(e.duplicateRange({8.0, 8.0}, {track1}).isEmpty());
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));
        }

        beginTest("Multitrack: a file's track merged into an empty track");
        {
            Edit e;
            const auto first = e.addTrack();
            const auto named = e.addTrack("Vocals");
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);

            // A file added above the empty track, then merged into it: the track keeps its place, id
            // and colour and takes the file's name.
            const auto added =
                e.addTrackWithFile(tmp.getChildFile("drums.wav"), 30.0, BeatGrid(120.0, 0.0, 4), std::nullopt, 0);
            e.mergeTrackInto(added, first);
            expectEquals(e.getTracks().size(), static_cast<size_t>(2));
            const auto& t = e.getTracks()[0];
            expect(t.id == first);
            expectEquals(t.name, juce::String("drums"));
            expectEquals(t.clips.size(), static_cast<size_t>(1));
            expect(t.clips.front().colour == t.colour);
            expectEquals(e.getSources().size(), static_cast<size_t>(1));

            // A named track keeps its name; clips overwrite what they land on.
            const auto second =
                e.addTrackWithFile(tmp.getChildFile("vox.wav"), 10.0, BeatGrid(120.0, 0.0, 4), std::nullopt, 1);
            e.mergeTrackInto(second, named);
            expectEquals(e.getTracks()[1].name, juce::String("Vocals"));
            const auto more = e.addTrackWithFile(tmp.getChildFile("vox2.wav"), 4.0, BeatGrid(120.0, 0.0, 4), 4.0);
            e.mergeTrackInto(more, named);
            expectEquals(e.getTracks().size(), static_cast<size_t>(2));
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(3)); // [0,4) [4,12) [12,20)

            // Each merge is one undo step.
            e.undo();
            expectEquals(e.getTracks().size(), static_cast<size_t>(3));
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));

            expect(Edit::isAutomaticTrackName("Track 12"));
            expect(!Edit::isAutomaticTrackName("Track"));
            expect(!Edit::isAutomaticTrackName("Track A"));
            expect(!Edit::isAutomaticTrackName("Vocals"));
        }

        beginTest("Multitrack: copy time across tracks and paste it back");
        {
            Edit e;
            load(e);
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            e.addTrackWithFile(tmp.getChildFile("b.wav"), 30.0, BeatGrid(120.0, 0.0, 4));
            const auto content = e.copyTime({0.0, 8.0});
            expectEquals(content.trackSpan, 2);
            expectEquals(content.clips.size(), static_cast<size_t>(2));

            e.paste(content, 64.0);
            expect(e.clipAt(0, 64.0) != nullptr && e.clipAt(1, 64.0) != nullptr);
            expectNear(e.clipAt(1, 64.0)->sourceStartSeconds, 0.0);

            // Onto the second track only: track 0's part goes to track 1, track 1's part is dropped.
            const auto pasted = e.paste(content, 0.0, 1);
            expectEquals(pasted.size(), 1);
        }

        beginTest("Multitrack: mixer settings, mute and solo");
        {
            Edit e;
            load(e);
            const auto a = e.getTracks()[0].id;
            const auto b = e.addTrack("Empty");
            e.setTrackVolume(a, 20.0f);
            expectEquals(e.getTracks()[0].mix.volumeDb, TrackMix::maxVolumeDb);
            e.setTrackPan(a, -3.0f);
            expectEquals(e.getTracks()[0].mix.pan, -1.0f);

            expect(Edit::isAudible(e.getTracks()[0], e.getTracks()));
            e.setTrackSoloed(b, true);
            expect(!Edit::isAudible(e.getTracks()[0], e.getTracks()));
            expect(Edit::isAudible(e.getTracks()[1], e.getTracks()));
            e.setTrackSoloed(a, true, true); // exclusive
            expect(!e.getTracks()[1].mix.soloed);
            e.setTrackMuted(a, true);
            expect(!Edit::isAudible(e.getTracks()[0], e.getTracks()));
        }

        beginTest("Multitrack: track operations undo and redo");
        {
            Edit e;
            load(e);
            const auto a = e.getTracks()[0].id;
            const auto clipA = e.getTracks()[0].clips.front().id;
            const auto ids = [&e]
            {
                std::vector<juce::Uuid> v;
                for (const auto& t : e.getTracks())
                    v.push_back(t.id);
                return v;
            };

            // addTrack at an insert index
            const auto b = e.addTrack("B");
            const auto c = e.addTrack("C", 0);
            expect((ids() == std::vector<juce::Uuid>{c, a, b}));
            e.undo();
            expect((ids() == std::vector<juce::Uuid>{a, b}));
            e.redo();
            expect((ids() == std::vector<juce::Uuid>{c, a, b}));
            expectEquals(e.getTracks()[0].name, juce::String("C"));
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));

            // moveTrack
            e.moveTrack(c, 2);
            expect((ids() == std::vector<juce::Uuid>{a, b, c}));
            e.undo();
            expect((ids() == std::vector<juce::Uuid>{c, a, b}));
            e.redo();
            expect((ids() == std::vector<juce::Uuid>{a, b, c}));
            expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1)); // clips travel with their track
            expect(e.getTracks()[0].clips.front().id == clipA);

            // setTrackName
            e.setTrackName(b, "Renamed");
            expectEquals(e.getTracks()[1].name, juce::String("Renamed"));
            e.undo();
            expectEquals(e.getTracks()[1].name, juce::String("B"));
            e.redo();
            expectEquals(e.getTracks()[1].name, juce::String("Renamed"));

            // setTrackColour
            const auto oldColour = e.getTracks()[1].colour;
            const auto newColour = oldColour == juce::Colours::red ? juce::Colours::blue : juce::Colours::red;
            e.setTrackColour(b, newColour);
            expect(e.getTracks()[1].colour == newColour);
            e.undo();
            expect(e.getTracks()[1].colour == oldColour);
            e.redo();
            expect(e.getTracks()[1].colour == newColour);

            // Move a clip to another track (the clip keeps its id) ...
            e.moveClips({clipA}, 0.0, 1);
            expect(e.getTracks()[0].clips.empty());
            expectEquals(e.getTracks()[1].clips.size(), static_cast<size_t>(1));
            expect(e.getTracks()[1].clips.front().id == clipA);
            e.undo();
            expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
            expect(e.getTracks()[0].clips.front().id == clipA);
            expect(e.getTracks()[1].clips.empty());
            e.redo();
            expect(e.getTracks()[0].clips.empty());
            expect(e.getTracks()[1].clips.front().id == clipA);
            e.undo();

            // ... and copy one to another track (alt-drag): the copy is new, the original stays.
            const auto copies = e.copyClips({clipA}, 0.0, 2);
            expectEquals(copies.size(), 1);
            expect(!(copies.getFirst() == clipA));
            expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
            expect(e.getTracks()[0].clips.front().id == clipA);
            expect(e.getTracks()[1].clips.empty());
            expectEquals(e.getTracks()[2].clips.size(), static_cast<size_t>(1));
            expect(e.getTracks()[2].clips.front().id == copies.getFirst());
            e.undo();
            expect(e.getTracks()[2].clips.empty());
            expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
            e.redo();
            expect(e.getTracks()[2].clips.front().id == copies.getFirst());
            expect(e.getTracks()[0].clips.front().id == clipA);

            // removeTrack, with its clips, undone and redone
            e.removeTrack(c);
            expect((ids() == std::vector<juce::Uuid>{a, b}));
            expect(e.findClip(copies.getFirst()) == nullptr);
            e.undo();
            expect((ids() == std::vector<juce::Uuid>{a, b, c}));
            expectEquals(e.getTracks()[2].clips.size(), static_cast<size_t>(1));
            expect(e.getTracks()[2].clips.front().id == copies.getFirst());
            e.redo();
            expect((ids() == std::vector<juce::Uuid>{a, b}));
            expect(e.findClip(copies.getFirst()) == nullptr);
            expect(e.findClip(clipA) != nullptr);
        }

        beginTest("Multitrack: placing clips on another track undoes and redoes in both modes");
        {
            for (const auto mode : {PlaceMode::overwrite, PlaceMode::crossfade})
            {
                Edit e;
                load(e);
                const auto clipA = e.getTracks()[0].clips.front().id;
                e.addTrack("B");
                const auto first = e.copyClips({clipA}, 0.0, 1, mode); // onto the empty track
                expectEquals(first.size(), 1);
                const auto before = e.getTracks()[1].clips.size();
                expectEquals(before, static_cast<size_t>(1));

                // Move the original onto the copy, overlapping it.
                e.moveClips({clipA}, 40.0, 1, mode);
                expect(e.getTracks()[0].clips.empty());
                const auto after = e.getTracks()[1].clips.size();
                expect(after >= 1);
                e.undo();
                expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
                expect(e.getTracks()[0].clips.front().id == clipA);
                expectEquals(e.getTracks()[1].clips.size(), before);
                expect(e.getTracks()[1].clips.front().id == first.getFirst());
                e.redo();
                expect(e.getTracks()[0].clips.empty());
                expectEquals(e.getTracks()[1].clips.size(), after);
                e.undo();

                const auto copies = e.copyClips({clipA}, 40.0, 1, mode);
                const auto copied = e.getTracks()[1].clips.size();
                expect(copied >= 1);
                expectEquals(copies.size(), 1);
                e.undo();
                expectEquals(e.getTracks()[1].clips.size(), before);
                expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
                e.redo();
                expectEquals(e.getTracks()[1].clips.size(), copied);
                expectEquals(e.getTracks()[0].clips.size(), static_cast<size_t>(1));
            }
        }

        beginTest("Multitrack: a second file's grid lays out its untouched clip again");
        {
            Edit e;
            load(e);
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            e.addTrackWithFile(tmp.getChildFile("b.wav"), 30.0, BeatGrid(120.0, 0.0, 4), 8.0);
            const auto sourceId = e.getSources()[1].id;
            e.setSourceGrid(sourceId, 120.0, 0.25); // bar 1 is half a beat in
            const auto& c = e.getTracks()[1].clips.front();
            expectNear(c.timelineStartBeats + (0.25 - c.sourceStartSeconds) / 0.5, 8.0); // still on bar 3
            expectNear(e.getBeatGrid().getFirstBeatSeconds(), 0.0); // the project grid is untouched
        }

        beginTest("A source's key is set undoably and touches nothing else");
        {
            Edit e;
            load(e);
            const auto sourceId = e.getSources()[0].id;
            expect(!e.getSources()[0].key.has_value());
            const auto before = e.getProjectState();

            e.setSourceKey(sourceId, SourceKey{7, false}, 0.61234);
            expect(e.getSources()[0].key == SourceKey{7, false});
            expectNear(e.getSources()[0].keyConfidence, 0.612); // kept to three decimals
            auto after = e.getProjectState();
            after.sources[0].key.reset();
            after.sources[0].keyConfidence = 0.0;
            expect(after == before); // only the key changed

            e.undo();
            expect(e.getProjectState() == before);
            e.redo();
            expect(e.getSources()[0].key == SourceKey{7, false});

            // Setting the same key again is no new undo step; clearing it is one.
            e.setSourceKey(sourceId, SourceKey{7, false}, 0.61234);
            e.undo();
            expect(!e.getSources()[0].key.has_value());
            e.redo();
            e.setSourceKey(sourceId, std::nullopt, 0.9);
            expect(!e.getSources()[0].key.has_value());
            expectNear(e.getSources()[0].keyConfidence, 0.0);

            // Detection sets the key in the same gesture as the grid: one undo step undoes both.
            Edit g;
            load(g);
            const auto id = g.getSources()[0].id;
            const auto start = g.getProjectState();
            g.beginGesture("Detect Tempo and Key");
            g.setSourceGrid(id, 124.0, 0.4);
            g.setSourceKey(id, SourceKey{9, true}, 0.5);
            g.endGesture();
            expect(g.getSources()[0].key.has_value());
            g.undo();
            expect(g.getProjectState() == start);
        }

        beginTest("New source gives one full-length clip");
        {
            Edit e;
            load(e);
            expectEquals(static_cast<int>(e.getClips().size()), 1);
            expectNear(e.getLengthBeats(), 120.0);
            expectEquals(e.getClips()[0].name, juce::String("a"));
        }

        beginTest("Initial clip aligns first downbeat to a bar");
        {
            Edit e;
            load(e);
            e.setFirstBeatSeconds(1.25); // downbeat 2.5 beats in -> clip starts on the beat at 0.25 s
            const auto& c = e.getClips()[0];
            expectNear(c.sourceStartSeconds, 0.25);
            // Two beats precede the downbeat, so the clip starts at beat 2 and the downbeat lands on beat 4.
            expectNear(c.timelineStartBeats, 2.0);
        }

        beginTest("A silent lead-in before bar 1 is left out, so the file's bar 1 is the timeline's bar 1");
        {
            // 134 BPM, a bar of silence, then the music starts on bar 1 (its first sample 3 ms early).
            const auto spb = 60.0 / 134.0;
            const auto bar1 = 4.0 * spb + 0.003;
            Edit e;
            e.setSource(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("song.wav"), 180.0,
                        bar1 - 0.003);
            e.setBeatGrid(BeatGrid(134.0, bar1, 4));
            const auto& c = e.getClips().front();
            expectNear(c.sourceStartSeconds, bar1);
            expectNear(c.timelineStartBeats, 0.0);
            // Without knowing where the sound starts, the silent bar is kept and bar 1 goes to bar 2.
            Edit unknown;
            unknown.setSource(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("song.wav"),
                              180.0);
            unknown.setBeatGrid(BeatGrid(134.0, bar1, 4));
            expectNear(unknown.getClips().front().timelineStartBeats + bar1 / spb -
                           unknown.getClips().front().sourceStartSeconds / spb,
                       4.0);

            // Still untouched: a new tempo lays it out again.
            e.setBpm(133.0);
            expectNear(e.getClips().front().sourceStartSeconds, bar1);
            expectNear(e.getClips().front().timelineStartBeats, 0.0);
        }

        beginTest("Sound before bar 1 is kept as a pickup from the beat line it starts on");
        {
            // 120 BPM; bar 1 at 3.0 s; sound from 1.8 s: the beats at 1.5, 2.0 and 2.5 s are a pickup.
            Edit e;
            e.addTrackWithFile(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("pick.wav"), 60.0,
                               BeatGrid(120.0, 3.0, 4), std::nullopt, std::nullopt, 1.8);
            const auto& c = e.getClips().front();
            expectNear(c.sourceStartSeconds, 1.5);
            expectNear(c.timelineStartBeats, 1.0); // three beats before bar 1, which lands on beat 4
        }

        beginTest("Split keeps total length, undo restores");
        {
            Edit e;
            load(e);
            const auto right = e.splitAt(32.0);
            expectEquals(right.size(), 1);
            expectEquals(static_cast<int>(e.getClips().size()), 2);
            expectNear(e.getClips()[1].timelineStartBeats, 32.0);
            expectNear(e.getClips()[1].sourceStartSeconds, 16.0);
            expectNear(e.getLengthBeats(), 120.0);

            expect(e.undo());
            expectEquals(static_cast<int>(e.getClips().size()), 1);
            expect(e.redo());
            expectEquals(static_cast<int>(e.getClips().size()), 2);
        }

        beginTest("Split outside a clip does nothing");
        {
            Edit e;
            load(e);
            expect(e.splitAt(0.0).isEmpty());
            expect(e.splitAt(200.0).isEmpty());
            expect(!e.getUndoManager().canUndo());
        }

        beginTest("Clear range leaves a gap");
        {
            Edit e;
            load(e);
            e.clearRange({16.0, 32.0});
            expectEquals(static_cast<int>(e.getClips().size()), 2);
            expect(e.clipAt(20.0) == nullptr);
            expectNear(e.getLengthBeats(), 120.0);
        }

        beginTest("Delete time closes the gap");
        {
            Edit e;
            load(e);
            e.deleteTime({16.0, 32.0});
            expectEquals(static_cast<int>(e.getClips().size()), 2);
            expectNear(e.getClips()[1].timelineStartBeats, 16.0);
            expectNear(e.getClips()[1].sourceStartSeconds, 16.0);
            expectNear(e.getLengthBeats(), 104.0);
        }

        beginTest("Duplicate time repeats the range");
        {
            Edit e;
            load(e);
            e.duplicateTime({0.0, 16.0});
            expectNear(e.getLengthBeats(), 136.0);
            const auto* copy = e.clipAt(16.0);
            expect(copy != nullptr);
            expectNear(copy->sourceStartSeconds, 0.0);
            expectNear(e.clipAt(32.0)->sourceStartSeconds, 8.0);
        }

        beginTest("Insert silence pushes material right");
        {
            Edit e;
            load(e);
            e.insertSilence({8.0, 12.0});
            expect(e.clipAt(10.0) == nullptr);
            expectNear(e.getLengthBeats(), 124.0);
        }

        beginTest("Moving a clip overwrites what it lands on");
        {
            Edit e;
            load(e);
            e.splitAt(16.0);
            e.splitAt(32.0);
            const auto middle = e.getClips()[1].id;
            e.moveClip(middle, 64.0); // beats 64..80 now play source 8..16 s
            expectEquals(static_cast<int>(e.getClips().size()), 4);
            expect(e.clipAt(20.0) == nullptr);
            expect(e.clipAt(70.0)->id == middle);
            expectNear(e.clipAt(80.0)->sourceStartSeconds, 40.0);
            expectNear(e.getLengthBeats(), 120.0);
        }

        beginTest("Moving can't go before zero");
        {
            Edit e;
            load(e);
            e.splitAt(16.0);
            e.moveClip(e.getClips()[1].id, -10.0);
            expectNear(e.getClips()[0].timelineStartBeats, 0.0);
            expectEquals(static_cast<int>(e.getClips().size()), 1);
        }

        beginTest("Trim start and end");
        {
            Edit e;
            load(e);
            const auto id = e.getClips()[0].id;
            e.trimClipStart(id, 8.0);
            expectNear(e.getClips()[0].timelineStartBeats, 8.0);
            expectNear(e.getClips()[0].sourceStartSeconds, 4.0);
            e.trimClipStart(id, -50.0); // clamps at source start
            expectNear(e.getClips()[0].timelineStartBeats, 0.0);
            e.trimClipEnd(id, 64.0);
            expectNear(e.getLengthBeats(), 64.0);
            e.trimClipEnd(id, 500.0); // clamps at source end
            expectNear(e.getLengthBeats(), 120.0);
        }

        beginTest("Gesture folds into one undo step");
        {
            Edit e;
            load(e);
            e.splitAt(16.0);
            const auto id = e.getClips()[1].id;
            e.beginGesture("Drag");
            for (int i = 1; i <= 10; ++i)
                e.moveClip(id, 16.0 + i);
            e.endGesture();
            expectNear(e.findClip(id)->timelineStartBeats, 26.0);
            e.undo();
            expectNear(e.findClip(id)->timelineStartBeats, 16.0);
        }

        beginTest("Tempo change keeps edited clips in place in seconds");
        {
            Edit e;
            load(e);
            e.splitAt(16.0); // edited, so no re-layout
            e.setBpm(60.0);  // 1 beat = 1 s
            expectNear(e.getClips()[1].timelineStartBeats, 8.0);
            expectNear(e.getLengthBeats(), 60.0);
        }

        beginTest("Loop region");
        {
            Edit e;
            load(e);
            e.setLoop({{4.0, 12.0}, true});
            expect(e.getLoop().enabled);
            e.setLoopEnabled(false);
            expect(!e.getLoop().enabled);
            expectNear(e.getLoop().range.end, 12.0);
        }

        beginTest("Master volume is undoable, limited and reset by a new source");
        {
            Edit e;
            load(e);
            expectEquals(e.getMaster().volumeDb, 0.0f);
            e.setMasterVolume(-6.0f);
            expectEquals(e.getMaster().volumeDb, -6.0f);
            expect(e.getProjectState().master.volumeDb < 0.0f);
            e.undo();
            expectEquals(e.getMaster().volumeDb, 0.0f);
            e.redo();
            expectEquals(e.getMaster().volumeDb, -6.0f);

            e.setMasterVolume(100.0f);
            expectEquals(e.getMaster().volumeDb, TrackMix::maxVolumeDb);
            e.setMasterVolume(-1000.0f);
            expectEquals(e.getMaster().volumeDb, TrackMix::minVolumeDb);

            // A drag is one undo step.
            e.setMasterVolume(0.0f);
            e.beginGesture("Master Volume");
            e.setMasterVolume(-1.0f);
            e.setMasterVolume(-2.0f);
            e.endGesture();
            e.undo();
            expectEquals(e.getMaster().volumeDb, 0.0f);

            e.setMasterVolume(-3.0f);
            load(e);
            expectEquals(e.getMaster().volumeDb, 0.0f);
        }

        runFadeTests();
    }

    void runFadeTests()
    {
        beginTest("Clip fades are set, limited to the clip and undoable");
        {
            Edit e;
            load(e); // one 60 s clip at beat 0
            const auto id = e.getClips().front().id;

            e.setClipFade(id, FadeEdge::in, 2.0);
            e.setClipFade(id, FadeEdge::out, 3.0);
            expectNear(e.getClips().front().fadeIn.seconds, 2.0);
            expectNear(e.getClips().front().fadeOut.seconds, 3.0);
            expectNear(e.getFadeBeats(e.getClips().front(), FadeEdge::out), 6.0);

            // A fade can't run past the other one or go negative.
            e.setClipFade(id, FadeEdge::in, 100.0);
            expectNear(e.getClips().front().fadeIn.seconds, 57.0);
            e.setClipFade(id, FadeEdge::in, -1.0);
            expectNear(e.getClips().front().fadeIn.seconds, 0.0);

            e.setClipFadeCurve(id, FadeEdge::out, FadeCurve::equalPower);
            expect(e.getClips().front().fadeOut.curve == FadeCurve::equalPower);
            e.undo();
            expect(e.getClips().front().fadeOut.curve == FadeCurve::linear);
            e.undo();
            expectNear(e.getClips().front().fadeIn.seconds, 57.0);

            e.removeClipFades(id);
            expect(!e.getClips().front().fadeIn.isActive() && !e.getClips().front().fadeOut.isActive());
        }

        beginTest("Split keeps the outer fades and puts none at the cut");
        {
            Edit e;
            load(e);
            const auto id = e.getClips().front().id;
            e.setClipFade(id, FadeEdge::in, 1.0);
            e.setClipFade(id, FadeEdge::out, 2.0);
            e.splitAt(40.0); // 20 s in

            const auto& clips = e.getClips();
            expectEquals(clips.size(), static_cast<size_t>(2));
            expectNear(clips[0].fadeIn.seconds, 1.0);
            expectNear(clips[0].fadeOut.seconds, 0.0);
            expectNear(clips[1].fadeIn.seconds, 0.0);
            expectNear(clips[1].fadeOut.seconds, 2.0);

            // A split inside a fade shortens it to the part that is left.
            e.splitAt(1.0); // 0.5 s in, inside the 1 s fade-in
            expectNear(e.getClips()[0].fadeIn.seconds, 0.5);
            expectNear(e.getClips()[0].fadeOut.seconds, 0.0);
        }

        beginTest("Trims clamp fades to the shorter clip");
        {
            Edit e;
            load(e);
            const auto id = e.getClips().front().id;
            e.setClipFade(id, FadeEdge::in, 20.0);
            e.setClipFade(id, FadeEdge::out, 20.0);
            e.trimClipEnd(id, 20.0); // 10 s long: the fades shrink in proportion
            const auto& c = e.getClips().front();
            expectNear(c.fadeIn.seconds, 5.0);
            expectNear(c.fadeOut.seconds, 5.0);
            e.trimClipStart(id, 16.0); // 2 s long
            expectNear(e.getClips().front().fadeIn.seconds + e.getClips().front().fadeOut.seconds, 2.0);
        }

        beginTest("Copy, paste and duplicate carry fades; cuts made by copying time have none");
        {
            Edit e;
            load(e);
            e.splitAt(16.0); // [0,16) [16,120)
            const auto first = e.getClips().front().id;
            e.setClipFade(first, FadeEdge::in, 0.5);
            e.setClipFade(first, FadeEdge::out, 1.0);

            const auto copied = e.copySelectedClips({first});
            const auto pasted = e.paste(copied, 40.0);
            const auto* p = e.findClip(pasted[0]);
            expect(p != nullptr && p->fadeIn == e.getClips().front().fadeIn &&
                   p->fadeOut == e.getClips().front().fadeOut);

            const auto copies = e.copyClips({first}, 60.0);
            expectNear(e.findClip(copies[0])->fadeOut.seconds, 1.0);

            // Copying beats 4..20 cuts the first clip at 4 (inside it, after its fade-in) and the
            // second at 20: the copied pieces have no fades at those cuts.
            const auto time = e.copyTime({4.0, 20.0});
            expectEquals(static_cast<int>(time.clips.size()), 2);
            expectNear(time.clips[0].clip.fadeIn.seconds, 0.0);
            expectNear(time.clips[0].clip.fadeOut.seconds, 1.0);
            expectNear(time.clips[1].clip.fadeOut.seconds, 0.0);

            e.duplicateTime({0.0, 16.0});
            expectNear(e.clipAt(0, 17.0)->fadeIn.seconds, 0.5);
            expectNear(e.clipAt(0, 17.0)->fadeOut.seconds, 1.0);
        }

        beginTest("Crossfade drops turn overlaps into crossfades; overwrite drops don't");
        {
            // A [0,16), a gap, B [32,48), C [48,120).
            const auto setUp = [this](Edit& e)
            {
                load(e);
                e.splitAt(16.0);
                e.splitAt(32.0);
                e.splitAt(48.0);
                e.deleteClips({e.getClips()[1].id});
                expectEquals(e.getClips().size(), static_cast<size_t>(3));
            };

            Edit overwrite;
            setUp(overwrite);
            const auto b = overwrite.getClips()[1].id;
            overwrite.moveClips({b}, -20.0); // B to [12,28), over A's last 4 beats
            expectNear(overwrite.getClips()[0].fadeOut.seconds, 0.0);
            expectNear(overwrite.findClip(b)->fadeIn.seconds, 0.0);

            Edit crossfade;
            setUp(crossfade);
            const auto moved = crossfade.getClips()[1].id;
            crossfade.moveClips({moved}, -20.0, 0, PlaceMode::crossfade);
            const auto& clips = crossfade.getClips();
            expectEquals(clips.size(), static_cast<size_t>(3));
            expectNear(crossfade.getClipEndBeats(clips[0]), 12.0); // A is cut where B starts...
            const auto* m = crossfade.findClip(moved);
            expectNear(m->fadeIn.seconds, 2.0); // ...and B fades in over the 4 beats it covered
            expect(m->fadeIn.curve == FadeCurve::equalPower);
            expectNear(m->fadeOut.seconds, 0.0);
            expectNear(clips[0].fadeOut.seconds, 0.0);

            // Dropped over the start of a clip: the dropped clip's fade-out covers the overlap.
            Edit before;
            setUp(before);
            const auto a = before.getClips()[0].id;
            before.moveClips({a}, 22.0, 0, PlaceMode::crossfade); // A to [22,38), over B's first 6 beats
            expectNear(before.findClip(a)->fadeOut.seconds, 3.0);
            expectNear(before.findClip(a)->fadeIn.seconds, 0.0);
            expectNear(before.getClips()[1].timelineStartBeats, 38.0);

            // Dropped in the middle of a clip: no clip end or start is under it, so it just overwrites.
            Edit middle;
            setUp(middle);
            const auto copies = middle.copyClips({middle.getClips()[0].id}, 60.0, 0, PlaceMode::crossfade);
            expectEquals(middle.getClips().size(), static_cast<size_t>(5)); // C is split around the copy
            expect(!middle.findClip(copies[0])->fadeIn.isActive() && !middle.findClip(copies[0])->fadeOut.isActive());
        }

        beginTest("Restored audio swaps a source's clips in one undo step and can switch back");
        {
            Edit e;
            load(e);
            e.splitAt(16.0);
            const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
            const auto other = e.addTrackWithFile(tmp.getChildFile("b.wav"), 30.0, BeatGrid(120.0, 0.0, 4));
            const auto originalId = e.getClips().front().sourceId;
            e.setSourceKey(originalId, SourceKey{9, true}, 0.8);
            const auto before = e.getProjectState();

            juce::ValueTree settings("Restoration");
            settings.setProperty("dehiss", 0.4, nullptr);
            const auto restoredId = e.useRestoredAudio(originalId, tmp.getChildFile("a-restored.wav"), 60.0, settings);
            expect(!restoredId.isNull());
            const auto* restored = e.findSource(restoredId);
            expect(restored != nullptr && restored->restoredFrom == originalId && restored->isRestored());
            expect(restored->restoration.tree.isEquivalentTo(settings));
            expect(restored->key == std::optional<SourceKey>(SourceKey{9, true}));
            expect(e.getPrimarySource()->id == originalId); // the original stays first
            for (const auto& c : e.getClips())
                expect(c.sourceId == restoredId);
            expect(e.findTrack(other)->clips.front().sourceId != restoredId); // other files are untouched
            expect(e.isUsingRestored(originalId) && e.isUsingRestored(restoredId));
            expect(e.findOriginalSource(restoredId)->id == originalId);
            expect(e.findRestoredSource(originalId)->id == restoredId);

            // Clips keep their positions and ranges.
            for (size_t i = 0; i < before.tracks[0].clips.size(); ++i)
            {
                const auto& a = before.tracks[0].clips[i];
                const auto& b = e.getClips()[i];
                expect(a.id == b.id);
                expectNear(a.timelineStartBeats, b.timelineStartBeats);
                expectNear(a.sourceStartSeconds, b.sourceStartSeconds);
                expectNear(a.sourceEndSeconds, b.sourceEndSeconds);
            }

            e.undo();
            expect(e.getProjectState() == before); // one step
            e.redo();
            expect(e.getClips().front().sourceId == restoredId);

            // Use Original keeps the restored version for Use Restored, and the grid follows the clips.
            e.setSourceGrid(restoredId, 126.0, 0.25);
            expect(e.useSourceVersion(restoredId, false));
            expect(e.getClips().front().sourceId == originalId);
            expect(!e.isUsingRestored(originalId));
            expect(e.findRestoredSource(originalId) != nullptr);
            expectNear(e.findSource(originalId)->bpm, 126.0);
            expect(!e.useSourceVersion(originalId, false)); // nothing to change
            expect(e.useSourceVersion(originalId, true));
            expect(e.getClips().front().sourceId == restoredId);
            e.undo();
            expect(e.getClips().front().sourceId == originalId);
            e.redo();

            // Deleting another track keeps both versions; restoring again replaces the restored one.
            e.removeTrack(other);
            expect(e.findSource(originalId) != nullptr && e.findSource(restoredId) != nullptr);
            const auto again = e.useRestoredAudio(restoredId, tmp.getChildFile("a-restored-2.wav"), 60.0, settings);
            expect(e.findSource(restoredId) == nullptr);
            expect(e.findRestoredSource(originalId)->id == again);
            expect(e.findSource(again)->restoredFrom == originalId);
            expectEquals(e.getSources().size(), static_cast<size_t>(2));

            // Deleting the track drops both.
            e.removeTrack(e.getTracks().front().id);
            expect(e.getSources().empty());

            // Unknown sources and empty files change nothing.
            Edit f;
            load(f);
            expect(f.useRestoredAudio(juce::Uuid(), tmp.getChildFile("x.wav"), 60.0, settings).isNull());
            expect(
                f.useRestoredAudio(f.getClips().front().sourceId, tmp.getChildFile("x.wav"), 0.0, settings).isNull());
            expect(!f.useSourceVersion(f.getClips().front().sourceId, true));
            expect(!f.getUndoManager().canUndo());
        }
    }
};

static EditTests editTests;

} // namespace gedit::model
