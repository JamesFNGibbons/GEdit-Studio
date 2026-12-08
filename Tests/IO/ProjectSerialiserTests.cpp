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

#include "IO/Project/ProjectSerialiser.h"

#include "Detail/TestHelpers.h"
#include "Model/WarpMarkers.h"

#include <vector>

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

        beginTest("Tracks, mixer settings and several sources round-trip");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.setSource(dir.getChild("a.wav"), 40.0);
            const auto vox = edit.addTrackWithFile(dir.getChild("vox.wav"), 20.0, model::BeatGrid(126.0, 0.2, 4));
            edit.setTrackVolume(vox, -4.5f);
            edit.setTrackPan(vox, 0.25f);
            edit.setTrackMuted(vox, true);
            edit.setTrackSoloed(edit.getTracks()[0].id, true);
            edit.setTrackName(vox, "Acapella");
            edit.setMasterVolume(-7.5f);
            const auto project = edit.getProjectState();

            const auto file = dir.getChild("multi.gedit");
            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expect(loaded == project);
            expectEquals(loaded.master.volumeDb, -7.5f);
            expectEquals(report.missingSources.size(), 2);
        }

        beginTest("A project saved before the master volume existed loads at 0 dB");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.setSource(dir.getChild("a.wav"), 40.0);
            edit.setMasterVolume(-3.0f);
            const auto file = dir.getChild("old.gedit");

            auto json = ProjectSerialiser::toJson(edit.getProjectState(), file);
            expect(json.getDynamicObject()->hasProperty("master"));
            json.getDynamicObject()->removeProperty("master");

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            const auto result = ProjectSerialiser::fromJson(json, file, loaded, report);
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(loaded.master.volumeDb, 0.0f);
            expectEquals(static_cast<int>(loaded.tracks.size()), 1);

            // Out-of-range values are limited rather than refused.
            json.getDynamicObject()->setProperty("master", juce::JSON::parse(R"({"volumeDb": 50.0})"));
            expect(ProjectSerialiser::fromJson(json, file, loaded, report).wasOk());
            expectEquals(loaded.master.volumeDb, model::TrackMix::maxVolumeDb);
        }

        beginTest("Clip fades round-trip; files without fades load with none");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.setSource(dir.getChild("a.wav"), 40.0);
            const auto ids = edit.splitAt(16.0);
            const auto left = edit.getClips().front().id;
            edit.setClipFade(left, model::FadeEdge::in, 0.123456789);
            edit.setClipFadeCurve(left, model::FadeEdge::in, model::FadeCurve::equalPower);
            edit.setClipFade(ids[0], model::FadeEdge::out, 2.5);
            const auto project = edit.getProjectState();
            const auto file = dir.getChild("fades.gedit");

            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expect(loaded == project);
            const auto& clips = loaded.tracks[0].clips;
            expectWithinAbsoluteError(clips[0].fadeIn.seconds, 0.123456789, 1.0e-12);
            expect(clips[0].fadeIn.curve == model::FadeCurve::equalPower);
            expect(clips[1].fadeOut.curve == model::FadeCurve::linear);
            expectWithinAbsoluteError(clips[1].fadeOut.seconds, 2.5, 1.0e-12);

            // Without the fade fields (an older file) clips have no fades; bad values are limited.
            auto json = ProjectSerialiser::toJson(project, file);
            auto* clip = json["tracks"][0]["clips"][0].getDynamicObject();
            for (const auto* key : {"fadeInSeconds", "fadeInCurve", "fadeOutSeconds", "fadeOutCurve"})
                clip->removeProperty(key);
            auto* other = json["tracks"][0]["clips"][1].getDynamicObject();
            other->setProperty("fadeInSeconds", -3.0);
            other->setProperty("fadeOutSeconds", 1.0e9);
            other->setProperty("fadeOutCurve", "wobbly");
            expect(ProjectSerialiser::fromJson(json, file, loaded, report).wasOk());
            expect(loaded.tracks[0].clips[0].fadeIn == model::ClipFade{});
            expect(loaded.tracks[0].clips[0].fadeOut == model::ClipFade{});
            const auto& limited = loaded.tracks[0].clips[1];
            expectEquals(limited.fadeIn.seconds, 0.0);
            expectWithinAbsoluteError(limited.fadeOut.seconds, limited.getSourceLengthSeconds(), 1.0e-9);
            expect(limited.fadeOut.curve == model::FadeCurve::linear);
        }

        beginTest("A version 1 project opens as one track");
        {
            TestDirectory dir;
            expect(dir.getChild("loop.wav").replaceWithText("x"));
            const auto file = dir.getChild("old.gedit");
            expect(file.replaceWithText(R"({"format":"gedit-project","version":1,
                "source":{"path":"/nowhere/loop.wav","relativePath":"loop.wav","lengthSeconds":48.0},
                "grid":{"bpm":124.0,"firstBeatSeconds":0.4,"beatsPerBar":4},
                "loop":{"startBeats":8.0,"endBeats":24.0,"enabled":true},
                "clips":[{"id":"11111111-1111-1111-1111-111111111111","name":"Intro","colour":"ff3fb6a8",
                          "sourceStartSeconds":0.4,"sourceEndSeconds":8.0,"timelineStartBeats":0.0,"gainDb":-2.0}]})"));

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            const auto result = ProjectSerialiser::load(file, loaded, report);
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(loaded.sources.size(), static_cast<size_t>(1));
            expect(loaded.sources[0].file == dir.getChild("loop.wav"));
            expectWithinAbsoluteError(loaded.sources[0].bpm, 124.0, 1e-9);
            expectEquals(loaded.tracks.size(), static_cast<size_t>(1));
            expectEquals(loaded.tracks[0].name, juce::String("loop"));
            expectEquals(loaded.tracks[0].clips.size(), static_cast<size_t>(1));
            expect(loaded.tracks[0].clips[0].sourceId == loaded.sources[0].id);
            expectEquals(loaded.tracks[0].clips[0].gainDb, -2.0f);
            expect(loaded.loop.enabled);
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
            expect(loaded.sources.front().file == dir.getChild("B/track.wav"));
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
            expect(loaded.sources.front().file == dir.getChild("gone.wav"));
            expect(report.missingSources[0].sourceId == loaded.sources.front().id);
        }

        beginTest("Newer, foreign and damaged files are refused without changing the output");
        {
            TestDirectory dir;
            const auto file = dir.getChild("edit.gedit");
            model::Edit::ProjectState untouched;
            untouched.loop.enabled = true;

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

        beginTest("A file's detected key round-trips; files saved without one load with none");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.addTrackWithFile(dir.getChild("a.wav"), 60.0);
            edit.addTrackWithFile(dir.getChild("b.wav"), 30.0);
            edit.setSourceKey(edit.getSources()[0].id, model::SourceKey{9, true}, 0.4142135623730951);
            const auto project = edit.getProjectState();
            const auto file = dir.getChild("key.gedit");

            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expect(loaded == project);
            expect(loaded.sources[0].key == model::SourceKey{9, true});
            expectWithinAbsoluteError(loaded.sources[0].keyConfidence, 0.414, 1e-12);
            expect(!loaded.sources[1].key.has_value());

            // An older file (no key) and a damaged key both load with no key.
            auto json = ProjectSerialiser::toJson(project, file);
            auto* source = json["sources"][0].getDynamicObject();
            source->removeProperty("key");
            model::Edit::ProjectState old;
            expect(ProjectSerialiser::fromJson(json, file, old, report).wasOk());
            expect(!old.sources[0].key.has_value());
            expectEquals(old.sources[0].keyConfidence, 0.0);

            auto badKey = juce::var(new juce::DynamicObject());
            badKey.getDynamicObject()->setProperty("tonic", 12);
            badKey.getDynamicObject()->setProperty("minor", true);
            source->setProperty("key", badKey);
            model::Edit::ProjectState damaged;
            expect(ProjectSerialiser::fromJson(json, file, damaged, report).wasOk());
            expect(!damaged.sources[0].key.has_value());
        }

        beginTest("The project tempo and each file's own tempo round-trip separately");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.addTrackWithFile(dir.getChild("a.wav"), 60.0, model::BeatGrid(124.0, 0.4, 4));
            edit.addTrackWithFile(dir.getChild("b.wav"), 30.0); // tempo unknown
            edit.setBpm(128.0);
            const auto project = edit.getProjectState();
            const auto file = dir.getChild("tempo.gedit");

            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expect(loaded == project);
            expectWithinAbsoluteError(loaded.grid.getBpm(), 128.0, 1e-9);
            expectWithinAbsoluteError(loaded.sources[0].bpm, 124.0, 1e-9);
            expectWithinAbsoluteError(loaded.sources[0].firstBeatSeconds, 0.4, 1e-9);
            expectEquals(loaded.sources[1].bpm, 0.0);

            // Loaded, they stay apart.
            model::Edit reopened;
            reopened.loadProjectState(loaded);
            reopened.setBpm(100.0);
            expectWithinAbsoluteError(reopened.getSources()[0].bpm, 124.0, 1e-9);
            expectEquals(reopened.getSources()[1].bpm, 0.0);
        }

        beginTest("A project saved while its grid was its first file's loads the same and still follows it");
        {
            // Files saved before the project grid was stored apart always hold the same tempo and bar 1 in
            // the grid and in the first source.
            TestDirectory dir;
            const auto file = dir.getChild("coupled.gedit");
            {
                model::Edit edit;
                edit.setSource(dir.getChild("a.wav"), 60.0);
                edit.setSourceGrid(edit.getSources()[0].id, 124.0, 0.4);
                expect(edit.getBeatGrid() == model::BeatGrid(124.0, 0.4, 4));
                expect(ProjectSerialiser::save(edit.getProjectState(), file).wasOk());
            }

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expect(loaded.grid == model::BeatGrid(124.0, 0.4, 4));
            expectWithinAbsoluteError(loaded.sources[0].bpm, 124.0, 1e-9);
            expectWithinAbsoluteError(loaded.sources[0].firstBeatSeconds, 0.4, 1e-9);

            model::Edit edit;
            edit.loadProjectState(loaded);
            const auto clipBefore = edit.getClips().front();
            edit.setSourceGrid(edit.getSources()[0].id, 125.0, 0.4); // the project still follows its first file
            expectWithinAbsoluteError(edit.getBeatGrid().getBpm(), 125.0, 1e-9);
            expectWithinAbsoluteError(edit.getClips().front().sourceStartSeconds, clipBefore.sourceStartSeconds, 1e-9);
        }

        beginTest("Original and restored versions round-trip; a missing restored file falls back to the original");
        {
            TestDirectory dir;
            const auto audio = dir.getChild("a.wav");
            const auto restoredFile = dir.getChild("Restored/a-restored.wav");
            expect(audio.replaceWithText("x"));
            expect(restoredFile.getParentDirectory().createDirectory().wasOk());
            expect(restoredFile.replaceWithText("y"));

            model::Edit edit;
            edit.addTrackWithFile(audio, 60.0);
            const auto originalId = edit.getSources()[0].id;
            juce::ValueTree settings("Restoration");
            settings.setProperty("outputTrimDb", -1.5, nullptr);
            settings.setProperty("preserveTransients", true, nullptr);
            juce::ValueTree module("declick");
            module.setProperty("enabled", true, nullptr);
            module.setProperty("strength", 0.75, nullptr);
            module.setProperty("count", 3, nullptr);
            settings.appendChild(module, nullptr);
            const auto restoredId = edit.useRestoredAudio(originalId, restoredFile, 60.0, settings);
            const auto project = edit.getProjectState();
            const auto file = dir.getChild("restored.gedit");

            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::load(file, loaded, report).wasOk());
            expect(loaded == project);
            expectEquals(loaded.sources.size(), static_cast<size_t>(2));
            expect(loaded.sources[1].id == restoredId && loaded.sources[1].restoredFrom == originalId);
            expect(loaded.sources[1].restoration.tree.isEquivalentTo(settings));
            expect(loaded.tracks[0].clips.front().sourceId == restoredId);
            expect(!loaded.sources[0].isRestored());
            expectEquals(report.restoredVersionsDropped, 0);

            // A project saved before restoration existed has neither field: nothing is restored.
            auto json = ProjectSerialiser::toJson(project, file);
            auto* restoredJson = json["sources"][1].getDynamicObject();
            expect(restoredJson->hasProperty("restoredFrom") && restoredJson->hasProperty("restoration"));
            expect(!json["sources"][0].getDynamicObject()->hasProperty("restoredFrom"));

            // The restored file is gone (the cache was cleared): the clips play the original again.
            expect(restoredFile.deleteFile());
            model::Edit::ProjectState fallback;
            ProjectLoadReport fallbackReport;
            expect(ProjectSerialiser::load(file, fallback, fallbackReport).wasOk());
            expectEquals(fallback.sources.size(), static_cast<size_t>(1));
            expect(fallback.sources[0].id == originalId);
            expect(fallback.tracks[0].clips.front().sourceId == originalId);
            expect(fallbackReport.missingSources.isEmpty());
            expectEquals(fallbackReport.restoredVersionsDropped, 1);
        }

        beginTest("Clip warp and pitch round-trip");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.addTrackWithFile(dir.getChild("a.wav"), 40.0, model::BeatGrid(120.0, 0.0, 4));
            const auto vox = edit.addTrackWithFile(dir.getChild("vox.wav"), 20.0, model::BeatGrid(96.0, 0.25, 4), 4.0);
            const auto id = edit.findTrack(vox)->clips.front().id;
            edit.setClipWarp(id, true);
            edit.setClipWarpMarkers(id, {{2.0, 3.2}, {0.5, 0.8}}); // sorted on the way in
            edit.setClipTranspose(id, -5);
            edit.setClipCents(id, 23);
            edit.setClipPreserveFormants(id, true);
            const auto project = edit.getProjectState();

            const auto file = dir.getChild("warp.gedit");
            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            const auto result = ProjectSerialiser::load(file, loaded, report);
            expect(result.wasOk(), result.getErrorMessage());
            expect(loaded == project);

            const auto& clip = loaded.tracks[1].clips.front();
            expect(clip.warp);
            expectWithinAbsoluteError(clip.sourceBpm, 96.0, 1e-9); // from the source, not the file
            expectEquals(clip.warpMarkers.size(), static_cast<size_t>(2));
            expectWithinAbsoluteError(clip.warpMarkers[0].sourceSeconds, 0.5, 1e-12);
            expectEquals(clip.transposeSemitones, -5);
            expectEquals(clip.cents, 23);
            expect(clip.preserveFormants);
            expect(!loaded.tracks[0].clips.front().warp);
            expect(file.loadFileAsString().contains("\"version\": 3"));
        }

        beginTest("A version 2 project opens with every clip unwarped, as it sounded");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.addTrackWithFile(dir.getChild("a.wav"), 40.0, model::BeatGrid(120.0, 0.0, 4));
            const auto vox = edit.addTrackWithFile(dir.getChild("vox.wav"), 20.0, model::BeatGrid(96.0, 0.25, 4), 4.0);
            edit.setClipWarp(edit.findTrack(vox)->clips.front().id, true);

            // As version 2 files were: no warp or pitch fields (and, here, a warp flag the migration
            // must override).
            const auto file = dir.getChild("v2.gedit");
            auto json = ProjectSerialiser::toJson(edit.getProjectState(), file);
            json.getDynamicObject()->setProperty("version", 2);
            for (const auto& track : *json["tracks"].getArray())
                for (const auto& clip : *track["clips"].getArray())
                {
                    auto* o = clip.getDynamicObject();
                    o->removeProperty("warpMarkers");
                    o->removeProperty("transposeSemitones");
                    o->removeProperty("cents");
                    o->removeProperty("preserveFormants");
                }

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            const auto result = ProjectSerialiser::fromJson(json, file, loaded, report);
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(loaded.tracks.size(), static_cast<size_t>(2));
            for (const auto& track : loaded.tracks)
                for (const auto& clip : track.clips)
                {
                    expect(!clip.warp);
                    expect(clip.warpMarkers.empty());
                    expectEquals(clip.transposeSemitones, 0);
                    expectEquals(clip.cents, 0);
                    expect(!clip.preserveFormants);
                }
            // The caller's JSON is left alone.
            expect(static_cast<bool>(json["tracks"][1]["clips"][0]["warp"]));
        }

        beginTest("An auto-warped clip's many markers round-trip exactly (issue #34)");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.addTrackWithFile(dir.getChild("live.wav"), 40.0, model::BeatGrid(120.0, 0.5, 4));
            const auto id = edit.getTracks().front().clips.front().id;
            // A drummer drifting from 118 to 122 BPM.
            std::vector<double> beats;
            for (double t = 0.5, bpm = 118.0; t < 38.0; t += 60.0 / bpm, bpm += 0.05)
                beats.push_back(t);
            expect(edit.autoWarpClip(id, beats, 1) > 50);
            edit.moveWarpMarkerToBeat(id, 5, edit.sourceSecondsToClipBeat(*edit.findClip(id), beats[4]) + 0.3);
            const auto project = edit.getProjectState();

            const auto file = dir.getChild("live.gedit");
            expect(ProjectSerialiser::save(project, file).wasOk());
            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            const auto result = ProjectSerialiser::load(file, loaded, report);
            expect(result.wasOk(), result.getErrorMessage());
            expect(loaded == project, "every marker reads back bit for bit");
            expect(model::WarpMarkers::isValid(loaded.tracks[0].clips[0].warpMarkers));
        }

        beginTest("Markers in a file that would run the beat line backwards are dropped on load");
        {
            TestDirectory dir;
            model::Edit edit;
            edit.addTrackWithFile(dir.getChild("a.wav"), 20.0, model::BeatGrid(120.0, 0.0, 4));
            const auto id = edit.getTracks().front().clips.front().id;
            edit.setClipWarp(id, true);
            edit.setClipWarpMarkers(id, {{1.0, 2.0}, {2.0, 4.0}, {3.0, 6.0}});

            const auto file = dir.getChild("bad.gedit");
            auto json = ProjectSerialiser::toJson(edit.getProjectState(), file);
            // Hand-edited: the middle marker now sits on a later beat than the one after it.
            auto* middle = json["tracks"][0]["clips"][0]["warpMarkers"][1].getDynamicObject();
            expect(middle != nullptr);
            if (middle != nullptr)
                middle->setProperty("beat", 9.0);

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::fromJson(json, file, loaded, report).wasOk());
            const auto& markers = loaded.tracks[0].clips[0].warpMarkers;
            expect(model::WarpMarkers::isValid(markers));
            expectEquals(markers.size(), static_cast<size_t>(2));
        }
    }
};

static ProjectSerialiserTests projectSerialiserTests;

} // namespace gedit::io
