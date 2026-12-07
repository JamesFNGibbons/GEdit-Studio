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

#include "IO/AtomicFileWriter.h"

#include <cmath>

namespace gedit::io
{

namespace
{
juce::String nameOf(const juce::File& projectFile) { return "\"" + projectFile.getFileName() + "\""; }

juce::Result damaged(const juce::File& projectFile, const juce::String& detail)
{
    return juce::Result::fail("The project " + nameOf(projectFile) + " is damaged (" + detail + ").");
}

/** A required finite number from `object`, or nullopt. */
std::optional<double> number(const juce::var& object, const char* key)
{
    const auto& v = object[key];
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return std::nullopt;
    const auto d = static_cast<double>(v);
    return std::isfinite(d) ? std::optional<double>(d) : std::nullopt;
}

juce::var makeObject() { return juce::var(new juce::DynamicObject()); }
} // namespace

juce::var ProjectSerialiser::toJson(const model::Edit::ProjectState& project, const juce::File& projectFile)
{
    auto root = makeObject();
    auto* r = root.getDynamicObject();
    r->setProperty("format", formatName);
    r->setProperty("version", currentVersion);

    auto source = makeObject();
    if (project.sourceFile != juce::File())
    {
        source.getDynamicObject()->setProperty("path", project.sourceFile.getFullPathName());
        source.getDynamicObject()->setProperty(
            "relativePath",
            project.sourceFile.getRelativePathFrom(projectFile.getParentDirectory()).replaceCharacter('\\', '/'));
    }
    source.getDynamicObject()->setProperty("lengthSeconds", project.sourceLengthSeconds);
    r->setProperty("source", source);

    auto grid = makeObject();
    grid.getDynamicObject()->setProperty("bpm", project.grid.getBpm());
    grid.getDynamicObject()->setProperty("firstBeatSeconds", project.grid.getFirstBeatSeconds());
    grid.getDynamicObject()->setProperty("beatsPerBar", project.grid.getBeatsPerBar());
    r->setProperty("grid", grid);

    auto loop = makeObject();
    loop.getDynamicObject()->setProperty("startBeats", project.loop.range.start);
    loop.getDynamicObject()->setProperty("endBeats", project.loop.range.end);
    loop.getDynamicObject()->setProperty("enabled", project.loop.enabled);
    r->setProperty("loop", loop);

    juce::Array<juce::var> clips;
    for (const auto& c : project.clips)
    {
        auto clip = makeObject();
        auto* o = clip.getDynamicObject();
        o->setProperty("id", c.id.toDashedString());
        o->setProperty("name", c.name);
        o->setProperty("colour", c.colour.toDisplayString(true));
        o->setProperty("sourceStartSeconds", c.sourceStartSeconds);
        o->setProperty("sourceEndSeconds", c.sourceEndSeconds);
        o->setProperty("timelineStartBeats", c.timelineStartBeats);
        o->setProperty("gainDb", static_cast<double>(c.gainDb));
        clips.add(clip);
    }
    r->setProperty("clips", clips);
    return root;
}

juce::Result ProjectSerialiser::migrate(juce::DynamicObject&, int fromVersion)
{
    // Version 1 is the first format. Each future version adds a step here, e.g.
    //   if (fromVersion < 2) { ...move the single source into a track list...; }
    juce::ignoreUnused(fromVersion);
    return juce::Result::ok();
}

juce::Result ProjectSerialiser::fromJson(const juce::var& json, const juce::File& projectFile,
                                         model::Edit::ProjectState& out, ProjectLoadReport& report)
{
    auto* root = json.getDynamicObject();
    if (root == nullptr || json["format"].toString() != formatName)
        return juce::Result::fail(nameOf(projectFile) + " isn't a GEdit Studio project.");

    const auto version = number(json, "version");
    if (!version || *version < 1)
        return damaged(projectFile, "missing version");
    if (*version > currentVersion)
        return juce::Result::fail("The project " + nameOf(projectFile) +
                                  " was saved by a newer version of GEdit Studio. Update the app to open it.");

    // Migrate a copy so the caller's data is never changed.
    auto copy = juce::JSON::parse(juce::JSON::toString(json));
    if (auto result = migrate(*copy.getDynamicObject(), static_cast<int>(*version)); result.failed())
        return result;

    model::Edit::ProjectState project;
    ProjectLoadReport found;

    // Source: the relative path first (the project moved with its audio), then the absolute path.
    const auto& source = copy["source"];
    const auto relative = source["relativePath"].toString();
    const auto absolute = source["path"].toString();
    if (relative.isNotEmpty() || absolute.isNotEmpty())
    {
        const auto byRelative =
            relative.isNotEmpty() ? projectFile.getParentDirectory().getChildFile(relative) : juce::File();
        const auto byAbsolute = juce::File::isAbsolutePath(absolute) ? juce::File(absolute) : juce::File();
        if (byRelative.existsAsFile())
            project.sourceFile = byRelative;
        else if (byAbsolute.existsAsFile())
            project.sourceFile = byAbsolute;
        else
        {
            project.sourceFile = byAbsolute != juce::File() ? byAbsolute : byRelative;
            found.missingSources.add(project.sourceFile);
        }
    }
    project.sourceLengthSeconds = juce::jmax(0.0, number(source, "lengthSeconds").value_or(0.0));

    const auto& grid = copy["grid"];
    const auto bpm = number(grid, "bpm");
    const auto firstBeat = number(grid, "firstBeatSeconds");
    const auto beatsPerBar = number(grid, "beatsPerBar");
    if (!bpm || *bpm <= 0.0 || !firstBeat || !beatsPerBar || *beatsPerBar < 1)
        return damaged(projectFile, "invalid beat grid");
    project.grid = model::BeatGrid(*bpm, *firstBeat, static_cast<int>(*beatsPerBar));

    const auto& loop = copy["loop"];
    const auto loopStart = number(loop, "startBeats");
    const auto loopEnd = number(loop, "endBeats");
    if (!loopStart || !loopEnd)
        return damaged(projectFile, "invalid loop");
    project.loop.range = {*loopStart, *loopEnd};
    project.loop.enabled = static_cast<bool>(loop["enabled"]);

    const auto* clips = copy["clips"].getArray();
    if (clips == nullptr)
        return damaged(projectFile, "missing clips");
    for (const auto& c : *clips)
    {
        const auto start = number(c, "sourceStartSeconds");
        const auto end = number(c, "sourceEndSeconds");
        const auto position = number(c, "timelineStartBeats");
        if (!start || !end || !position || *end <= *start)
            return damaged(projectFile, "invalid clip");

        model::Clip clip;
        clip.id = juce::Uuid(c["id"].toString());
        if (clip.id.isNull())
            clip.id = juce::Uuid();
        clip.name = c["name"].toString();
        clip.colour = juce::Colour::fromString(c["colour"].toString());
        clip.sourceStartSeconds = *start;
        clip.sourceEndSeconds = *end;
        clip.timelineStartBeats = *position;
        clip.gainDb = static_cast<float>(number(c, "gainDb").value_or(0.0));
        project.clips.push_back(clip);
    }

    out = std::move(project);
    report = std::move(found);
    return juce::Result::ok();
}

juce::Result ProjectSerialiser::save(const model::Edit::ProjectState& project, const juce::File& projectFile)
{
    const auto result = AtomicFileWriter::writeText(projectFile, juce::JSON::toString(toJson(project, projectFile)));
    if (result.failed())
        return juce::Result::fail("Couldn't save " + nameOf(projectFile) + ": " + result.getErrorMessage());
    return result;
}

juce::Result ProjectSerialiser::load(const juce::File& projectFile, model::Edit::ProjectState& out,
                                     ProjectLoadReport& report)
{
    if (!projectFile.existsAsFile())
        return juce::Result::fail("The project " + nameOf(projectFile) + " doesn't exist.");

    juce::var json;
    if (const auto parsed = juce::JSON::parse(projectFile.loadFileAsString(), json); parsed.failed())
        return damaged(projectFile, "not valid JSON");

    return fromJson(json, projectFile, out, report);
}

} // namespace gedit::io
