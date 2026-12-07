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

#include "Engine/AudioEngine.h"

#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../IO/Detail/TestHelpers.h"

#include <memory>

namespace gedit::engine
{

/** The engine's message-thread API: adding tracks, preparing projects and meter lookups. The mixing
    itself is covered by the ArrangementRenderer and OfflineRenderer tests. Nothing here plays audio
    (the engine may open the default output device, but transport stays stopped). */
class AudioEngineTests : public juce::UnitTest
{
public:
    AudioEngineTests() : juce::UnitTest("AudioEngine", "GEdit") {}

    static constexpr double rate = 48000.0;

    void runTest() override
    {
        // Created here rather than with the test object, which is constructed before JUCE is initialised.
        formats = std::make_unique<io::AudioFormats>();
        runEngineTests();
        formats.reset();
    }

    juce::File writeFile(const io::TestDirectory& dir, const juce::String& fileName, double seconds)
    {
        const auto file = dir.getChild(fileName);
        io::AudioExportSettings settings;
        settings.bitDepth = 32;
        const auto r = io::AudioFileWriter(*formats).write(
            io::makeSines({220.0, 330.0}, static_cast<int>(seconds * rate), rate, 0.5f), rate, settings, file);
        expect(r.wasOk(), r.getErrorMessage());
        return file;
    }

    void runEngineTests()
    {
        io::TestDirectory dir;
        const auto first = writeFile(dir, "first.wav", 8.0);
        const auto second = writeFile(dir, "second.wav", 4.0);
        const auto missing = dir.getChild("missing.wav");

        model::Edit edit;
        AudioEngine engine(edit, *formats);

        beginTest("Track levels are 0 for unknown tracks and bad channels");
        {
            expectEquals(engine.getTrackLevel(juce::Uuid(), 0), 0.0f);
            expectEquals(engine.getTrackLevel(juce::Uuid::null(), 1), 0.0f);
        }

        beginTest("Adding a track to an empty edit starts it");
        {
            engine.setPositionBeats(12.0);
            juce::Uuid id;
            const auto r = engine.addTrackFromFile(first, std::nullopt, std::nullopt, &id);
            expect(r.wasOk(), r.getErrorMessage());
            expectEquals(static_cast<int>(edit.getTracks().size()), 1);
            expect(edit.getTracks().front().id == id);
            expectWithinAbsoluteError(edit.getSources().front().lengthSeconds, 8.0, 1.0e-9);
            expectEquals(engine.getPositionBeats(), 0.0);
            expect(edit.getUndoManager().canUndo()); // undoable, unlike loadSource
            expectEquals(engine.getTrackLevel(id, 0), 0.0f);
            expectEquals(engine.getTrackLevel(id, 2), 0.0f);
        }

        beginTest("Adding a track to a non-empty edit doesn't stop playback");
        {
            engine.play();
            juce::Uuid id;
            const auto r = engine.addTrackFromFile(second, 4.0, 0, &id);
            expect(r.wasOk(), r.getErrorMessage());
            expect(engine.isPlaying());
            engine.stop();

            expectEquals(static_cast<int>(edit.getTracks().size()), 2);
            expect(edit.getTracks().front().id == id); // inserted at index 0
            expectEquals(static_cast<int>(edit.getSources().size()), 2);
            expectWithinAbsoluteError(edit.findSource(edit.getTracks().front().clips.front().sourceId)->lengthSeconds,
                                      4.0, 1.0e-9);

            // The same file again shares the decode and still gets its own source.
            expect(engine.addTrackFromFile(second).wasOk());
            expectEquals(static_cast<int>(edit.getTracks().size()), 3);
        }

        beginTest("A file that can't be decoded changes nothing and is named");
        {
            const auto before = edit.getProjectState();
            const auto r = engine.addTrackFromFile(missing);
            expect(r.failed());
            expect(r.getErrorMessage().contains("missing.wav"));
            expect(edit.getProjectState() == before);
        }

        beginTest("Removing a track and undoing it keeps everything consistent");
        {
            const auto id = edit.getTracks().front().id;
            edit.removeTrack(id);
            expectEquals(static_cast<int>(edit.getTracks().size()), 2);
            expect(edit.undo());
            expectEquals(static_cast<int>(edit.getTracks().size()), 3);
            expect(edit.redo());
            expect(edit.undo());
            expectEquals(engine.getTrackLevel(id, 0), 0.0f);

            edit.setTrackMuted(id, true);
            expectEquals(engine.getTrackLevel(id, 0), 0.0f);
        }

        beginTest("prepareProject fails without changing anything when a file is missing");
        {
            model::Edit::ProjectState project;
            project.sources = {{juce::Uuid(), first, 1.0, 120.0, 0.0}, {juce::Uuid(), missing, 2.0, 120.0, 0.0}};
            const auto copy = project;
            const auto r = engine.prepareProject(project);
            expect(r.failed());
            expect(r.getErrorMessage().contains("missing.wav"));
            expect(project == copy);
        }

        beginTest("prepareProject decodes every source and fixes their lengths");
        {
            engine.play();
            model::Edit::ProjectState project;
            project.sources = {{juce::Uuid(), first, 1.0, 120.0, 0.0}, {juce::Uuid(), second, 1.0, 120.0, 0.0}};
            const auto r = engine.prepareProject(project);
            expect(r.wasOk(), r.getErrorMessage());
            expect(!engine.isPlaying());
            expectWithinAbsoluteError(project.sources[0].lengthSeconds, 8.0, 1.0e-9);
            expectWithinAbsoluteError(project.sources[1].lengthSeconds, 4.0, 1.0e-9);

            edit.loadProjectState(project);
            expectEquals(static_cast<int>(edit.getSources().size()), 2);
        }

        beginTest("loadSource resets the edit to one track");
        {
            expect(engine.loadSource(second).wasOk());
            expectEquals(static_cast<int>(edit.getTracks().size()), 1);
            expect(!edit.getUndoManager().canUndo());
            expect(engine.loadSource(missing).failed());
            expectEquals(static_cast<int>(edit.getTracks().size()), 1);
        }
    }

private:
    std::unique_ptr<io::AudioFormats> formats;
};

static AudioEngineTests audioEngineTests;

} // namespace gedit::engine
