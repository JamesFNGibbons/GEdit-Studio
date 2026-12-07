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

#include "Model/Edit.h"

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
            expectNear(content.clips.front().timelineStartBeats, 0.0);
            expectNear(content.clips.front().sourceStartSeconds, 4.0);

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
            expectNear(content.clips[1].timelineStartBeats, 16.0);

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

        beginTest("Split keeps total length, undo restores");
        {
            Edit e;
            load(e);
            const auto right = e.splitAt(32.0);
            expect(right.has_value());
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
            expect(!e.splitAt(0.0).has_value());
            expect(!e.splitAt(200.0).has_value());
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
    }
};

static EditTests editTests;

} // namespace gedit::model
