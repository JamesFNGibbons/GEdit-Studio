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

#include "Engine/TrackLoader.h"

#include "Engine/AudioEngine.h"
#include "IO/AudioFileWriter.h"

#include "../IO/Detail/TestHelpers.h"

#include <memory>
#include <optional>

namespace gedit::engine
{

/** Loads run on a real JobQueue; the test drives its callbacks by hand (no message loop). Nothing
    plays (the engine may open the default output device, but transport stays stopped). */
class TrackLoaderTests : public juce::UnitTest
{
public:
    TrackLoaderTests() : juce::UnitTest("TrackLoader", "GEdit") {}

    static constexpr double rate = 44100.0;

    void runTest() override
    {
        // Created here rather than with the test object, which is constructed before JUCE is initialised.
        formats = std::make_unique<io::AudioFormats>();
        runLoaderTests();
        formats.reset();
    }

private:
    juce::File writeFile(const io::TestDirectory& dir, const juce::String& name, double seconds)
    {
        const auto file = dir.getChild(name);
        io::AudioExportSettings settings;
        settings.bitDepth = 24;
        const auto r = io::AudioFileWriter(*formats).write(
            io::makeSines({220.0, 330.0}, static_cast<int>(seconds * rate), rate, 0.5f), rate, settings, file);
        expect(r.wasOk(), r.getErrorMessage());
        return file;
    }

    /** Start a load and drive the queue until it calls back. The sleep only spaces out the polling. */
    std::optional<TrackLoader::Outcome> loadAndWait(TrackLoader& loader, core::JobQueue& queue,
                                                    TrackLoader::Request request,
                                                    const std::function<void()>& whileDecoding = {})
    {
        std::optional<TrackLoader::Outcome> outcome;
        loader.load(std::move(request), [&outcome](const TrackLoader::Outcome& o) { outcome = o; });
        expect(loader.isLoading());
        if (whileDecoding)
            whileDecoding();
        waitFor(queue, [&] { return outcome.has_value(); });
        expect(outcome.has_value());
        return outcome;
    }

    static void waitFor(core::JobQueue& queue, const std::function<bool()>& done)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + 20000u;
        while (!done() && juce::Time::getMillisecondCounter() < deadline)
        {
            queue.dispatchPendingCallbacks();
            juce::Thread::sleep(1);
        }
    }

    int numTracks(const model::Edit& edit) const { return static_cast<int>(edit.getTracks().size()); }

    void runLoaderTests()
    {
        io::TestDirectory dir;
        const auto first = writeFile(dir, "first.wav", 6.0);
        const auto second = writeFile(dir, "second.wav", 3.0);
        const auto third = writeFile(dir, "third.wav", 2.0);
        const auto missing = dir.getChild("missing.wav");

        model::Edit edit;
        AudioEngine engine(edit, *formats);
        core::JobQueue queue(2);
        TrackLoader loader(engine, edit, queue);

        beginTest("A new-edit load starts the edit from the first file and adds the rest as one step");
        {
            engine.setPositionBeats(12.0);
            TrackLoader::Request request;
            request.files = {first, second};
            request.newEdit = true;
            const auto outcome = loadAndWait(loader, queue, request);
            expect(!loader.isLoading());
            expect(outcome->startedNewEdit);
            expect(!outcome->cancelled);
            expect(outcome->errors.isEmpty());
            expectEquals(numTracks(edit), 2);
            expectEquals(outcome->tracks.size(), 2);
            expect(outcome->files[0] == first && outcome->files[1] == second);
            expect(outcome->tracks[0] == edit.getTracks()[0].id);
            expectEquals(static_cast<int>(outcome->newEditState.tracks.size()), 1);
            expectEquals(engine.getPositionBeats(), 0.0);
            expectWithinAbsoluteError(edit.getSources().front().lengthSeconds, 6.0, 1.0e-9);

            // The new edit has no history; the rest is one undo step.
            expect(edit.undo());
            expectEquals(numTracks(edit), 1);
            expect(!edit.getUndoManager().canUndo());
            expect(edit.redo());
            expectEquals(numTracks(edit), 2);
        }

        beginTest("Several dropped files make one track each, at the drop index and beat, as one undo step");
        {
            const auto before = edit.getProjectState();
            TrackLoader::Request request;
            request.files = {second, third};
            request.insertIndex = 1;
            request.downbeatAtBeats = 8.0;
            const auto outcome = loadAndWait(loader, queue, request);
            expect(!outcome->startedNewEdit);
            expectEquals(outcome->tracks.size(), 2);
            expectEquals(numTracks(edit), 4);
            expect(edit.getTracks()[1].id == outcome->tracks[0]);
            expect(edit.getTracks()[2].id == outcome->tracks[1]);
            expect(edit.getTracks()[0].id == before.tracks[0].id);

            // Bar 1 of each file lands where a direct addTrackWithFile would put it.
            for (int i = 0; i < 2; ++i)
            {
                model::Edit reference;
                reference.loadProjectState(before);
                const auto& track = edit.getTracks()[static_cast<size_t>(1 + i)];
                const auto* source = edit.findSource(track.clips.front().sourceId);
                const auto id = reference.addTrackWithFile(source->file, source->lengthSeconds, std::nullopt, 8.0, 1,
                                                           source->soundStartSeconds);
                expectWithinAbsoluteError(track.clips.front().timelineStartBeats,
                                          reference.findTrack(id)->clips.front().timelineStartBeats, 1.0e-9);
            }

            expect(edit.undo());
            expect(edit.getProjectState() == before);
            expect(edit.redo());
            expectEquals(numTracks(edit), 4);
        }

        beginTest("A file that fails is reported by name; the others are still added");
        {
            TrackLoader::Request request;
            request.files = {missing, third};
            const auto outcome = loadAndWait(loader, queue, request);
            expectEquals(outcome->errors.size(), 1);
            expect(outcome->errors[0].contains("missing.wav"));
            expectEquals(outcome->tracks.size(), 1);
            expect(outcome->files[0] == third);
            expectEquals(numTracks(edit), 5);
            expect(edit.getTracks().back().id == outcome->tracks[0]);

            // Only failures: nothing changes.
            const auto before = edit.getProjectState();
            TrackLoader::Request bad;
            bad.files = {missing};
            const auto none = loadAndWait(loader, queue, bad);
            expectEquals(none->errors.size(), 1);
            expect(none->tracks.isEmpty());
            expect(edit.getProjectState() == before);
        }

        beginTest("A cancelled load changes nothing and says so");
        {
            const auto before = edit.getProjectState();
            const auto canUndoBefore = edit.getUndoManager().getUndoDescription();
            TrackLoader::Request request;
            request.files = {first, second};
            std::optional<TrackLoader::Outcome> outcome;
            const auto id = loader.load(request, [&outcome](const TrackLoader::Outcome& o) { outcome = o; });
            loader.cancel(id);
            waitFor(queue, [&] { return outcome.has_value(); });
            expect(outcome.has_value() && outcome->cancelled);
            expect(outcome->tracks.isEmpty() && outcome->errors.isEmpty());
            expect(!loader.isLoading());
            expect(edit.getProjectState() == before);
            expect(edit.getUndoManager().getUndoDescription() == canUndoBefore);

            // cancelAll too.
            outcome.reset();
            loader.load(request, [&outcome](const TrackLoader::Outcome& o) { outcome = o; });
            loader.cancelAll();
            waitFor(queue, [&] { return outcome.has_value(); });
            expect(outcome.has_value() && outcome->cancelled);
            expect(edit.getProjectState() == before);
        }

        beginTest("The first file fills an empty track, keeping its place and id; the rest go below it");
        {
            const auto empty = edit.addTrack({}, 1);
            const auto count = numTracks(edit);
            TrackLoader::Request request;
            request.files = {third, second};
            request.insertIndex = 0; // the drop's own index; the empty track's place wins
            request.intoTrack = empty;
            const auto outcome = loadAndWait(loader, queue, request);
            expectEquals(outcome->tracks.size(), 2);
            expect(outcome->tracks[0] == empty);
            expectEquals(numTracks(edit), count + 1);
            expect(edit.getTracks()[1].id == empty);
            expect(!edit.getTracks()[1].clips.empty());
            expect(edit.getTracks()[2].id == outcome->tracks[1]);
            expect(edit.undo());
            expectEquals(numTracks(edit), count);
            expect(edit.findTrack(empty) != nullptr && edit.findTrack(empty)->clips.empty());
        }

        beginTest("Changes to the edit while decoding are checked when the load is applied");
        {
            // The empty track to fill is deleted, and the insert index no longer exists.
            const auto empty = edit.addTrack({});
            TrackLoader::Request request;
            request.files = {second};
            request.insertIndex = numTracks(edit) - 1;
            request.intoTrack = empty;
            const auto outcome = loadAndWait(loader, queue, request,
                                             [&]
                                             {
                                                 edit.removeTrack(empty);
                                                 edit.removeTrack(edit.getTracks().back().id);
                                             });
            expectEquals(outcome->tracks.size(), 1);
            expect(outcome->tracks[0] != empty);
            expect(edit.findTrack(empty) == nullptr);
            expect(edit.getTracks().back().id == outcome->tracks[0]); // clamped to the end

            // The track to fill gets a clip meanwhile: the file goes on a new track instead.
            const auto filled = edit.addTrack({}, 0);
            const auto count = numTracks(edit);
            TrackLoader::Request onto;
            onto.files = {third};
            onto.intoTrack = filled;
            const auto outcome2 = loadAndWait(loader, queue, onto,
                                              [&]
                                              {
                                                  juce::Uuid id;
                                                  expect(engine.addTrackFromFile(second, std::nullopt, 0, &id).wasOk());
                                                  edit.mergeTrackInto(id, filled);
                                              });
            expectEquals(outcome2->tracks.size(), 1);
            expect(outcome2->tracks[0] != filled);
            expectEquals(numTracks(edit), count + 1);

            // A new-edit load into an edit that has tracks by now just adds its files at the end.
            TrackLoader::Request fresh;
            fresh.files = {first};
            fresh.newEdit = true;
            const auto added = loadAndWait(loader, queue, fresh);
            expect(!added->startedNewEdit);
            expect(edit.getTracks().back().id == added->tracks[0]);
            expect(edit.getUndoManager().canUndo());
        }

        beginTest("Destroying the loader cancels its loads without calling back");
        {
            const auto before = edit.getProjectState();
            bool called = false;
            {
                TrackLoader shortLived(engine, edit, queue);
                TrackLoader::Request request;
                request.files = {first, second};
                shortLived.load(request, [&called](const TrackLoader::Outcome&) { called = true; });
            }
            waitFor(queue, [&] { return queue.isIdle(); });
            expect(queue.isIdle());
            expect(!called);
            expect(edit.getProjectState() == before);
        }

        beginTest("A load with no files does nothing");
        {
            bool called = false;
            expectEquals(loader.load({}, [&called](const TrackLoader::Outcome&) { called = true; }),
                         static_cast<TrackLoader::LoadId>(0));
            expect(!loader.isLoading());
            expect(!called);
        }
    }

    std::unique_ptr<io::AudioFormats> formats;
};

static TrackLoaderTests trackLoaderTests;

} // namespace gedit::engine
