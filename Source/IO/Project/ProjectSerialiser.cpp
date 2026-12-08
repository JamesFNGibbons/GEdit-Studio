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

#include "IO/AtomicFileWriter.h"
#include "Model/WarpMarkers.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <system_error>
#include <vector>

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

/** How a fade curve is spelled in project files. */
juce::String curveName(model::FadeCurve curve)
{
    return curve == model::FadeCurve::equalPower ? "equalPower" : "linear";
}

void set(juce::var& object, const juce::Identifier& key, const juce::var& value)
{
    object.getDynamicObject()->setProperty(key, value);
}

juce::var clipToJson(const model::Clip& c)
{
    auto clip = makeObject();
    set(clip, "id", c.id.toDashedString());
    set(clip, "sourceId", c.sourceId.toDashedString());
    set(clip, "name", c.name);
    set(clip, "colour", c.colour.toDisplayString(true));
    set(clip, "sourceStartSeconds", c.sourceStartSeconds);
    set(clip, "sourceEndSeconds", c.sourceEndSeconds);
    set(clip, "timelineStartBeats", c.timelineStartBeats);
    set(clip, "gainDb", static_cast<double>(c.gainDb));
    set(clip, "fadeInSeconds", c.fadeIn.seconds);
    set(clip, "fadeInCurve", curveName(c.fadeIn.curve));
    set(clip, "fadeOutSeconds", c.fadeOut.seconds);
    set(clip, "fadeOutCurve", curveName(c.fadeOut.curve));
    set(clip, "warp", c.warp);
    juce::Array<juce::var> markers;
    for (const auto& m : c.warpMarkers)
    {
        auto marker = makeObject();
        set(marker, "sourceSeconds", m.sourceSeconds);
        set(marker, "beat", m.beat);
        markers.add(marker);
    }
    set(clip, "warpMarkers", markers);
    set(clip, "transposeSemitones", c.transposeSemitones);
    set(clip, "cents", c.cents);
    set(clip, "preserveFormants", c.preserveFormants);
    return clip;
}

/** A fade read from a clip's JSON. Both fields are optional (files from before fades have neither). */
model::ClipFade fadeFromJson(const juce::var& clip, const char* secondsKey, const char* curveKey)
{
    model::ClipFade fade;
    fade.seconds = juce::jmax(0.0, number(clip, secondsKey).value_or(0.0));
    fade.curve = clip[curveKey].toString() == curveName(model::FadeCurve::equalPower) ? model::FadeCurve::equalPower
                                                                                      : model::FadeCurve::linear;
    return fade;
}

juce::Uuid uuidOrNew(const juce::var& v)
{
    juce::Uuid id(v.toString());
    return id.isNull() ? juce::Uuid() : id;
}

/** A ValueTree as JSON ({"type", "properties", "children"}), keeping each property's type (number,
    bool, string), so it loads back equivalent. */
juce::var treeToJson(const juce::ValueTree& tree)
{
    auto object = makeObject();
    set(object, "type", tree.getType().toString());
    auto properties = makeObject();
    for (int i = 0; i < tree.getNumProperties(); ++i)
    {
        const auto name = tree.getPropertyName(i);
        const auto& value = tree.getProperty(name);
        // Only plain values: a property that can't be written as JSON (binary, objects) is skipped.
        if (value.isDouble() || value.isInt() || value.isInt64() || value.isBool() || value.isString())
            set(properties, name, value);
    }
    set(object, "properties", properties);
    juce::Array<juce::var> children;
    for (const auto& child : tree)
        children.add(treeToJson(child));
    set(object, "children", children);
    return object;
}

/** treeToJson()'s output as a ValueTree; an invalid tree if `json` isn't one. */
juce::ValueTree treeFromJson(const juce::var& json, int depth = 0)
{
    const auto type = json["type"].toString();
    if (json.getDynamicObject() == nullptr || type.isEmpty() || depth > 32 ||
        !juce::Identifier::isValidIdentifier(type))
        return {};
    juce::ValueTree tree{juce::Identifier(type)};
    if (const auto* properties = json["properties"].getDynamicObject())
        for (const auto& property : properties->getProperties())
            if (!property.value.isObject() && !property.value.isArray())
                tree.setProperty(property.name, property.value, nullptr);
    if (const auto* children = json["children"].getArray())
        for (const auto& child : *children)
            if (const auto loaded = treeFromJson(child, depth + 1); loaded.isValid())
                tree.appendChild(loaded, nullptr);
    return tree;
}

/** A device chain as a JSON array of {id, type, enabled, state}. */
juce::var chainToJson(const model::EffectChainState& chain)
{
    juce::Array<juce::var> slots;
    for (const auto& s : chain.slots)
    {
        auto slot = makeObject();
        set(slot, "id", s.id.toDashedString());
        set(slot, "type", s.typeId);
        set(slot, "enabled", s.enabled);
        if (s.state.isValid())
            set(slot, "state", treeToJson(s.state));
        slots.add(slot);
    }
    return slots;
}

/** A chain chainToJson() wrote. Optional: a missing or unreadable list is an empty chain (files saved
    before devices existed), and slots without a type are skipped. */
model::EffectChainState chainFromJson(const juce::var& json)
{
    model::EffectChainState chain;
    if (const auto* slots = json.getArray())
    {
        for (const auto& s : *slots)
        {
            model::EffectSlot slot;
            slot.typeId = s["type"].toString();
            if (slot.typeId.isEmpty())
                continue;
            slot.id = uuidOrNew(s["id"]);
            if (chain.find(slot.id) != nullptr)
                slot.id = juce::Uuid();
            slot.enabled = s.hasProperty("enabled") ? static_cast<bool>(s["enabled"]) : true;
            slot.state = treeFromJson(s["state"]);
            chain.slots.push_back(std::move(slot));
        }
    }
    return chain;
}

/** A double spelled so that juce::JSON reads it back bit for bit. juce::JSON writes at most 15 decimal
    places, and its reader keeps 18 digits counted from the first non-zero one before the point (zeros
    after the point count), so a value such as 0.0123456789012345678 comes back a few ulps out. JUCE's own
    spelling is kept whenever it reads back exactly; otherwise the shortest round-trip scientific form
    (at most 17 significant digits) is used, which always does. */
juce::String exactNumber(double value)
{
    const auto plain = juce::JSON::toString(juce::var(value));
    if (!std::isfinite(value) || juce::exactlyEqual(plain.getDoubleValue(), value))
        return plain;

    std::array<char, 40> buffer{};
    const auto result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::scientific);
    if (result.ec != std::errc())
        return plain;
    return juce::String(buffer.data(), static_cast<size_t>(result.ptr - buffer.data()));
}

/** Writes `v` as indented JSON, like juce::JSON::toString but with every double exact (see exactNumber). */
void writeExactJson(juce::MemoryOutputStream& out, const juce::var& v, int depth)
{
    const auto indent = [&out](int level) { out << juce::String::repeatedString("  ", level); };

    if (auto* object = v.getDynamicObject())
    {
        const auto& properties = object->getProperties();
        if (properties.isEmpty())
        {
            out << "{}";
            return;
        }
        out << "{";
        for (int i = 0; i < properties.size(); ++i)
        {
            out << (i > 0 ? ",\n" : "\n");
            indent(depth + 1);
            out << juce::JSON::toString(juce::var(properties.getName(i).toString())) << ": ";
            writeExactJson(out, properties.getValueAt(i), depth + 1);
        }
        out << "\n";
        indent(depth);
        out << "}";
    }
    else if (const auto* array = v.getArray())
    {
        if (array->isEmpty())
        {
            out << "[]";
            return;
        }
        out << "[";
        for (int i = 0; i < array->size(); ++i)
        {
            out << (i > 0 ? ",\n" : "\n");
            indent(depth + 1);
            writeExactJson(out, array->getReference(i), depth + 1);
        }
        out << "\n";
        indent(depth);
        out << "]";
    }
    else if (v.isDouble())
    {
        out << exactNumber(static_cast<double>(v));
    }
    else
    {
        out << juce::JSON::toString(v);
    }
}
} // namespace

juce::var ProjectSerialiser::toJson(const model::Edit::ProjectState& project, const juce::File& projectFile)
{
    auto root = makeObject();
    set(root, "format", formatName);
    set(root, "version", currentVersion);

    auto grid = makeObject();
    set(grid, "bpm", project.grid.getBpm());
    set(grid, "firstBeatSeconds", project.grid.getFirstBeatSeconds());
    set(grid, "beatsPerBar", project.grid.getBeatsPerBar());
    set(root, "grid", grid);

    juce::Array<juce::var> sources;
    for (const auto& s : project.sources)
    {
        auto source = makeObject();
        set(source, "id", s.id.toDashedString());
        set(source, "path", s.file.getFullPathName());
        set(source, "relativePath",
            s.file.getRelativePathFrom(projectFile.getParentDirectory()).replaceCharacter('\\', '/'));
        set(source, "lengthSeconds", s.lengthSeconds);
        set(source, "bpm", s.bpm);
        set(source, "firstBeatSeconds", s.firstBeatSeconds);
        if (s.key)
        {
            auto key = makeObject();
            set(key, "tonic", s.key->tonic);
            set(key, "minor", s.key->isMinor);
            set(key, "confidence", s.keyConfidence);
            set(source, "key", key);
        }
        if (s.isRestored())
        {
            set(source, "restoredFrom", s.restoredFrom.toDashedString());
            if (s.restoration.tree.isValid())
                set(source, "restoration", treeToJson(s.restoration.tree));
        }
        sources.add(source);
    }
    set(root, "sources", sources);

    juce::Array<juce::var> tracks;
    for (const auto& t : project.tracks)
    {
        auto track = makeObject();
        set(track, "id", t.id.toDashedString());
        set(track, "name", t.name);
        set(track, "colour", t.colour.toDisplayString(true));

        auto mix = makeObject();
        set(mix, "volumeDb", static_cast<double>(t.mix.volumeDb));
        set(mix, "pan", static_cast<double>(t.mix.pan));
        set(mix, "muted", t.mix.muted);
        set(mix, "soloed", t.mix.soloed);
        set(track, "mix", mix);
        set(track, "devices", chainToJson(t.devices));

        juce::Array<juce::var> clips;
        for (const auto& c : t.clips)
            clips.add(clipToJson(c));
        set(track, "clips", clips);
        tracks.add(track);
    }
    set(root, "tracks", tracks);

    auto loop = makeObject();
    set(loop, "startBeats", project.loop.range.start);
    set(loop, "endBeats", project.loop.range.end);
    set(loop, "enabled", project.loop.enabled);
    set(root, "loop", loop);

    auto master = makeObject();
    set(master, "volumeDb", static_cast<double>(project.master.volumeDb));
    set(master, "devices", chainToJson(project.master.devices));
    set(master, "chainBypassed", project.master.chainBypassed);
    set(root, "master", master);
    return root;
}

juce::Result ProjectSerialiser::migrate(juce::DynamicObject& root, int fromVersion)
{
    if (fromVersion < 2)
    {
        // Version 1: one "source" object and one "clips" list. Becomes one source and one track.
        const auto source = root.getProperty("source");
        const auto sourceId = juce::Uuid().toDashedString();
        const auto grid = root.getProperty("grid");

        juce::Array<juce::var> sources;
        const auto path = source["path"].toString();
        const auto relative = source["relativePath"].toString();
        if (path.isNotEmpty() || relative.isNotEmpty())
        {
            auto s = makeObject();
            set(s, "id", sourceId);
            set(s, "path", path);
            set(s, "relativePath", relative);
            set(s, "lengthSeconds", source["lengthSeconds"]);
            set(s, "bpm", grid["bpm"]);
            set(s, "firstBeatSeconds", grid["firstBeatSeconds"]);
            sources.add(s);
        }

        juce::Array<juce::var> clips;
        juce::String colour = model::clipColourForIndex(0).toDisplayString(true);
        if (const auto* old = root.getProperty("clips").getArray())
        {
            for (auto clip : *old)
            {
                if (auto* o = clip.getDynamicObject())
                    o->setProperty("sourceId", sourceId);
                clips.add(clip);
            }
            if (!old->isEmpty())
                colour = old->getFirst()["colour"].toString();
        }

        auto track = makeObject();
        set(track, "id", juce::Uuid().toDashedString());
        const auto name = path.isNotEmpty() ? path : relative;
        set(track, "name",
            name.replaceCharacter('\\', '/')
                .fromLastOccurrenceOf("/", false, false)
                .upToLastOccurrenceOf(".", false, false));
        set(track, "colour", colour);
        set(track, "mix", makeObject());
        set(track, "clips", clips);

        juce::Array<juce::var> tracks;
        if (!sources.isEmpty() || !clips.isEmpty())
            tracks.add(track);

        root.removeProperty("source");
        root.removeProperty("clips");
        root.setProperty("sources", sources);
        root.setProperty("tracks", tracks);
    }

    if (fromVersion < 3)
    {
        // Version 2 had no time-stretching: every clip played at its source's speed. Saying so
        // explicitly keeps older projects sounding the same whatever the default for new clips.
        if (const auto* tracks = root.getProperty("tracks").getArray())
            for (const auto& track : *tracks)
                if (const auto* clips = track["clips"].getArray())
                    for (const auto& clip : *clips)
                        if (auto* o = clip.getDynamicObject())
                            o->setProperty("warp", false);
    }

    // Each future version adds a step here.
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
    auto copy = json.clone();
    if (auto result = migrate(*copy.getDynamicObject(), static_cast<int>(*version)); result.failed())
        return result;

    model::Edit::ProjectState project;
    ProjectLoadReport found;

    const auto& grid = copy["grid"];
    const auto bpm = number(grid, "bpm");
    const auto firstBeat = number(grid, "firstBeatSeconds");
    const auto beatsPerBar = number(grid, "beatsPerBar");
    if (!bpm || *bpm <= 0.0 || !firstBeat || !beatsPerBar || *beatsPerBar < 1)
        return damaged(projectFile, "invalid beat grid");
    project.grid = model::BeatGrid(*bpm, *firstBeat, static_cast<int>(*beatsPerBar));

    const auto* sources = copy["sources"].getArray();
    if (sources == nullptr)
        return damaged(projectFile, "missing sources");
    for (const auto& s : *sources)
    {
        model::Source source;
        source.id = uuidOrNew(s["id"]);
        source.lengthSeconds = juce::jmax(0.0, number(s, "lengthSeconds").value_or(0.0));
        source.bpm = juce::jmax(0.0, number(s, "bpm").value_or(0.0));
        source.firstBeatSeconds = number(s, "firstBeatSeconds").value_or(0.0);
        // Optional: files saved before keys were detected, or with an unreadable key, load with none.
        if (const auto& key = s["key"]; key.getDynamicObject() != nullptr && key["tonic"].isInt() &&
                                        key["minor"].isBool() && static_cast<int>(key["tonic"]) >= 0 &&
                                        static_cast<int>(key["tonic"]) < 12)
        {
            source.key = model::SourceKey{static_cast<int>(key["tonic"]), static_cast<bool>(key["minor"])};
            source.keyConfidence = juce::jlimit(0.0, 1.0, number(key, "confidence").value_or(0.0));
        }
        // Optional: a restored version of another source (files saved before restoration have none).
        if (const auto restoredFrom = s["restoredFrom"].toString(); restoredFrom.isNotEmpty())
        {
            source.restoredFrom = juce::Uuid(restoredFrom);
            if (!source.restoredFrom.isNull())
                source.restoration = model::StoredTree{treeFromJson(s["restoration"])};
        }

        // The relative path first (the project moved with its audio), then the absolute path.
        const auto relative = s["relativePath"].toString();
        const auto absolute = s["path"].toString();
        const auto byRelative =
            relative.isNotEmpty() ? projectFile.getParentDirectory().getChildFile(relative) : juce::File();
        const auto byAbsolute = juce::File::isAbsolutePath(absolute) ? juce::File(absolute) : juce::File();
        if (byRelative.existsAsFile())
            source.file = byRelative;
        else if (byAbsolute.existsAsFile())
            source.file = byAbsolute;
        else
        {
            source.file = byAbsolute != juce::File() ? byAbsolute : byRelative;
            found.missingSources.add({source.id, source.file});
        }

        for (const auto& existing : project.sources)
            if (existing.id == source.id)
                return damaged(projectFile, "duplicate source");
        project.sources.push_back(source);
    }

    const auto& loop = copy["loop"];
    const auto loopStart = number(loop, "startBeats");
    const auto loopEnd = number(loop, "endBeats");
    if (!loopStart || !loopEnd)
        return damaged(projectFile, "invalid loop");
    project.loop.range = {*loopStart, *loopEnd};
    project.loop.enabled = static_cast<bool>(loop["enabled"]);

    // Optional (older files have no master): 0 dB.
    project.master.volumeDb = juce::jlimit(model::TrackMix::minVolumeDb, model::TrackMix::maxVolumeDb,
                                           static_cast<float>(number(copy["master"], "volumeDb").value_or(0.0)));
    // Optional too (older files have no devices): an empty master chain, not bypassed.
    project.master.devices = chainFromJson(copy["master"]["devices"]);
    project.master.chainBypassed = static_cast<bool>(copy["master"]["chainBypassed"]);

    const auto* tracks = copy["tracks"].getArray();
    if (tracks == nullptr)
        return damaged(projectFile, "missing tracks");
    for (const auto& t : *tracks)
    {
        model::Track track;
        track.id = uuidOrNew(t["id"]);
        track.name = t["name"].toString();
        track.colour = juce::Colour::fromString(t["colour"].toString());

        const auto& mix = t["mix"];
        track.mix.volumeDb = juce::jlimit(model::TrackMix::minVolumeDb, model::TrackMix::maxVolumeDb,
                                          static_cast<float>(number(mix, "volumeDb").value_or(0.0)));
        track.mix.pan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(number(mix, "pan").value_or(0.0)));
        track.mix.muted = static_cast<bool>(mix["muted"]);
        track.mix.soloed = static_cast<bool>(mix["soloed"]);
        track.devices = chainFromJson(t["devices"]);

        const auto* clips = t["clips"].getArray();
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
            clip.id = uuidOrNew(c["id"]);
            clip.sourceId = juce::Uuid(c["sourceId"].toString());
            if (std::none_of(project.sources.begin(), project.sources.end(),
                             [&](const model::Source& s) { return s.id == clip.sourceId; }))
                return damaged(projectFile, "a clip refers to an unknown audio file");
            clip.name = c["name"].toString();
            clip.colour = juce::Colour::fromString(c["colour"].toString());
            clip.sourceStartSeconds = *start;
            clip.sourceEndSeconds = *end;
            clip.timelineStartBeats = *position;
            clip.gainDb = static_cast<float>(number(c, "gainDb").value_or(0.0));
            clip.fadeIn = fadeFromJson(c, "fadeInSeconds", "fadeInCurve");
            clip.fadeOut = fadeFromJson(c, "fadeOutSeconds", "fadeOutCurve");
            clip.warp = static_cast<bool>(c["warp"]);
            if (const auto* markers = c["warpMarkers"].getArray())
                for (const auto& m : *markers)
                    if (const auto seconds = number(m, "sourceSeconds"), beat = number(m, "beat"); seconds && beat)
                        clip.warpMarkers.push_back({*seconds, *beat});
            // Sorted, and any marker that would make the beat line run backwards dropped.
            clip.warpMarkers = model::WarpMarkers::sanitised(std::move(clip.warpMarkers));
            clip.transposeSemitones =
                juce::jlimit(-model::Clip::maxTransposeSemitones, model::Clip::maxTransposeSemitones,
                             static_cast<int>(std::lround(number(c, "transposeSemitones").value_or(0.0))));
            clip.cents = juce::jlimit(-model::Clip::maxCents, model::Clip::maxCents,
                                      static_cast<int>(std::lround(number(c, "cents").value_or(0.0))));
            clip.preserveFormants = static_cast<bool>(c["preserveFormants"]);
            clip.clampFades();
            track.clips.push_back(clip);
        }
        project.tracks.push_back(track);
    }

    // A restored file that is gone (e.g. the restore cache was cleared) while its original is still
    // there: the clips play the original again, rather than asking the user to find a cache file.
    const auto isMissing = [&found](const juce::Uuid& id)
    {
        return std::any_of(found.missingSources.begin(), found.missingSources.end(),
                           [&](const MissingSource& m) { return m.sourceId == id; });
    };
    std::vector<juce::Uuid> dropped;
    for (const auto& source : project.sources)
    {
        if (!source.isRestored() || !isMissing(source.id) || isMissing(source.restoredFrom))
            continue;
        if (std::none_of(project.sources.begin(), project.sources.end(),
                         [&](const model::Source& s) { return s.id == source.restoredFrom; }))
            continue;
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (clip.sourceId == source.id)
                    clip.sourceId = source.restoredFrom;
        dropped.push_back(source.id);
    }
    for (const auto& id : dropped)
    {
        std::erase_if(project.sources, [&](const model::Source& s) { return s.id == id; });
        found.missingSources.removeIf([&](const MissingSource& m) { return m.sourceId == id; });
    }
    found.restoredVersionsDropped = static_cast<int>(dropped.size());

    // Each clip's copy of its source's tempo (not saved: it comes from the source).
    for (auto& track : project.tracks)
        for (auto& clip : track.clips)
            for (const auto& source : project.sources)
                if (source.id == clip.sourceId)
                    clip.sourceBpm = source.bpm;

    out = std::move(project);
    report = std::move(found);
    return juce::Result::ok();
}

juce::Result ProjectSerialiser::save(const model::Edit::ProjectState& project, const juce::File& projectFile)
{
    juce::MemoryOutputStream text;
    writeExactJson(text, toJson(project, projectFile), 0);
    const auto result = AtomicFileWriter::writeText(projectFile, text.toString());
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
