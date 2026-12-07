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

#include "IO/Project/ProjectSerialiser.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class ProjectSerialiserTests : public juce::UnitTest
{
public:
    ProjectSerialiserTests() : juce::UnitTest("ProjectSerialiser", "GEdit") {}

    static model::Edit::ProjectState makeProject(const juce::File& source)
    {
        model::Edit edit;
        edit.setSource(source, 61.234567891234);
        edit.setBeatGrid(model::BeatGrid(123.456789, 0.4012345, 4));
        edit.splitAt(16.0);
        edit.setClipGain(edit.getClips().front().id, -4.5f);
        edit.setClipName(edit.getClips().back().id, juce::CharPointer_UTF8("Dr\xc3\xb6p"));
        edit.setLoop({{4.0, 20.0}, true});
        return edit.getProjectState();
    }

    void runTest() override
    {
        beginTest("Save then load gives an identical project");
        {
            TestDirectory dir;
            const auto audio = dir.getChild("Audio/track.wav");
            expect(audio.getParentDirectory().createDirectory().wasOk());
            expect(audio.replaceWithText("x"));
            const auto project = makeProject(audio);
            const auto file = dir.getChild("My Edit.gedit");

            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            const auto result = ProjectSerialiser::load(file, loaded, report);
            expect(result.wasOk(), result.getErrorMessage());
            expect(loaded == project);
            expect(report.missingSources.isEmpty());
            expect(file.loadFileAsString().contains("\"relativePath\": \"Audio/track.wav\""));
        }

        beginTest("A project moved with its audio finds the audio by relative path");
        {
            TestDirectory dir;
            const auto audio = dir.getChild("A/track.wav");
            expect(audio.getParentDirectory().createDirectory().wasOk());
            expect(audio.replaceWithText("x"));
            expect(ProjectSerialiser::save(makeProject(audio), dir.getChild("A/edit.gedit")).wasOk());
            expect(dir.getChild("A").moveFileTo(dir.getChild("B")));

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(dir.getChild("B/edit.gedit"), loaded, report).wasOk());
            expect(loaded.sourceFile == dir.getChild("B/track.wav"));
            expect(report.missingSources.isEmpty());
        }

        beginTest("Missing audio is reported, not fatal");
        {
            TestDirectory dir;
            const auto file = dir.getChild("edit.gedit");
            expect(ProjectSerialiser::save(makeProject(dir.getChild("gone.wav")), file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expectEquals(report.missingSources.size(), 1);
            expect(loaded.sourceFile == dir.getChild("gone.wav"));
        }

        beginTest("Newer, foreign and damaged files are refused without changing the output");
        {
            TestDirectory dir;
            const auto file = dir.getChild("edit.gedit");
            model::Edit::ProjectState untouched;
            untouched.sourceLengthSeconds = 1.0;

            auto check = [&](const juce::String& text, const juce::String& expectedPhrase)
            {
                expect(file.replaceWithText(text));
                auto out = untouched;
                ProjectLoadReport report;
                const auto result = ProjectSerialiser::load(file, out, report);
                expect(result.failed());
                expect(result.getErrorMessage().contains(expectedPhrase), result.getErrorMessage());
                expect(out == untouched);
            };

            auto json = ProjectSerialiser::toJson(makeProject(dir.getChild("a.wav")), file);
            json.getDynamicObject()->setProperty("version", ProjectSerialiser::currentVersion + 1);
            check(juce::JSON::toString(json), "newer version");
            check("{\"format\": \"something-else\"}", "isn't a GEdit Studio project");
            check("{ not json", "damaged");

            json.getDynamicObject()->setProperty("version", ProjectSerialiser::currentVersion);
            json.getDynamicObject()->setProperty("grid", juce::var());
            check(juce::JSON::toString(json), "damaged");

            model::Edit::ProjectState out;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(dir.getChild("nope.gedit"), out, report).failed());
        }

        beginTest("Saving into a missing folder creates it");
        {
            TestDirectory dir;
            const auto file = dir.getChild("new/folder/edit.gedit");
            expect(ProjectSerialiser::save(makeProject(dir.getChild("a.wav")), file).wasOk());
            expect(file.existsAsFile());
        }
    }
};

static ProjectSerialiserTests projectSerialiserTests;

} // namespace gedit::io
