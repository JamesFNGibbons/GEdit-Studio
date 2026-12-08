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

#include "IO/Analysis/AnalysisCache.h"

#include "IO/AppSettings.h"
#include "IO/AtomicFileWriter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace gedit::io
{

namespace
{
/** The shortest decimal form of `value` that reads back as exactly the same double. */
juce::String exactNumber(double value)
{
    if (!std::isfinite(value))
        return "0";
    char text[40] = {};
    for (int digits = 15; digits <= 17; ++digits)
    {
        std::snprintf(text, sizeof(text), "%.*g", digits, value);
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is the point
        if (std::strtod(text, nullptr) == value)
            break;
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
    }
    return text;
}

/** Writes one flat JSON object, field by field. */
class JsonWriter
{
public:
    JsonWriter& field(const char* name)
    {
        text << (first ? "{\"" : ", \"") << name << "\": ";
        first = false;
        return *this;
    }
    JsonWriter& raw(const char* s)
    {
        text << s;
        return *this;
    }
    JsonWriter& string(const juce::String& s)
    {
        text << '"' << s << '"';
        return *this;
    }
    JsonWriter& number(double value)
    {
        text << exactNumber(value);
        return *this;
    }
    JsonWriter& integer(int value)
    {
        text << value;
        return *this;
    }
    JsonWriter& boolean(bool value)
    {
        text << (value ? "true" : "false");
        return *this;
    }
    juce::String finish() const { return text + (first ? "{}" : "}"); }

private:
    juce::String text;
    bool first = true;
};

/** A required finite number from `object`, or nullopt. */
std::optional<double> number(const juce::var& object, const char* key)
{
    if (!object.hasProperty(key))
        return std::nullopt;
    const auto& v = object[key];
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return std::nullopt;
    const auto d = static_cast<double>(v);
    return std::isfinite(d) ? std::optional<double>(d) : std::nullopt;
}

/** A required whole number from `object`, or nullopt. */
std::optional<int> integer(const juce::var& object, const char* key)
{
    const auto& v = object[key];
    return v.isInt() || v.isInt64() ? std::optional<int>(static_cast<int>(v)) : std::nullopt;
}

std::optional<bool> boolean(const juce::var& object, const char* key)
{
    const auto& v = object[key];
    return v.isBool() ? std::optional<bool>(static_cast<bool>(v)) : std::nullopt;
}

/** Beat times as base64 of little-endian float64s: about 11 characters a beat, and exact. */
juce::String encodeTimes(const std::vector<double>& times)
{
    juce::MemoryOutputStream out;
    for (const auto t : times)
        out.writeDouble(t); // little-endian
    return juce::Base64::toBase64(out.getData(), out.getDataSize());
}

std::optional<std::vector<double>> decodeTimes(const juce::String& text)
{
    juce::MemoryOutputStream bytes;
    if (!juce::Base64::convertFromBase64(bytes, text) || bytes.getDataSize() % sizeof(double) != 0)
        return std::nullopt;
    juce::MemoryInputStream in(bytes.getData(), bytes.getDataSize(), false);
    std::vector<double> times(bytes.getDataSize() / sizeof(double));
    for (auto& t : times)
    {
        t = in.readDouble();
        if (!std::isfinite(t))
            return std::nullopt;
    }
    return times;
}
} // namespace

AnalysisCache::AnalysisCache(const juce::File& f, juce::int64 limit) : folder(f), maxBytes(limit) {}

juce::File AnalysisCache::getDefaultFolder()
{
    return AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory().getChildFile("GEdit Studio Analysis");
}

juce::String AnalysisCache::makeKey(const ContentHash& hash, const dsp::analysis::AnalysisOptions& options, int version)
{
    return hash.toString() + "-a" + juce::String(version) + "-" + options.getFingerprint();
}

juce::File AnalysisCache::getFileFor(const ContentHash& hash, const dsp::analysis::AnalysisOptions& options) const
{
    return folder.getChildFile(makeKey(hash, options) + fileExtension);
}

juce::String AnalysisCache::serialise(const ContentHash& hash, const dsp::analysis::TrackAnalysis& a,
                                      const dsp::analysis::AnalysisOptions& options, int version)
{
    // Written by hand rather than with juce::JSON, which rounds some doubles: a cached result must read back
    // exactly as analysed. Every string written is plain ASCII that needs no escaping.
    JsonWriter w;
    w.field("format").string(formatName);
    w.field("formatVersion").integer(formatVersion);
    w.field("analyserVersion").integer(version);
    w.field("options").string(options.getFingerprint());
    w.field("hash").string(hash.toString());

    w.field("bpm").number(a.bpm);
    w.field("tempoConfidence").number(a.tempoConfidence);
    w.field("tempoCandidates").raw("[");
    for (size_t i = 0; i < a.tempoCandidates.size(); ++i)
        w.raw(i > 0 ? ", [" : "[")
            .number(a.tempoCandidates[i].bpm)
            .raw(", ")
            .number(a.tempoCandidates[i].score)
            .raw("]");
    w.raw("]");
    w.field("firstBeatSeconds").number(a.firstBeatSeconds);
    w.field("beatTimes").string(encodeTimes(a.beatTimes));
    w.field("trackedBeatTimes").string(encodeTimes(a.trackedBeatTimes));
    w.field("transientTimes").string(encodeTimes(a.transientTimes));
    w.field("downbeatFromAccents").boolean(a.downbeatFromAccents);
    w.field("downbeatConfidence").number(a.downbeatConfidence);
    w.field("audioStartSeconds").number(a.audioStartSeconds);
    if (a.key)
        w.field("key").raw("{\"tonic\": ").integer(a.key->tonic).raw(", \"minor\": ").boolean(a.key->isMinor).raw("}");
    w.field("keyConfidence").number(a.keyConfidence);
    return w.finish();
}

std::optional<dsp::analysis::TrackAnalysis> AnalysisCache::deserialise(const juce::String& text,
                                                                       const ContentHash& hash,
                                                                       const dsp::analysis::AnalysisOptions& options)
{
    juce::var json;
    if (juce::JSON::parse(text, json).failed() || json.getDynamicObject() == nullptr)
        return std::nullopt;
    if (json["format"].toString() != formatName || integer(json, "formatVersion") != formatVersion ||
        integer(json, "analyserVersion") != dsp::analysis::analyserVersion ||
        json["options"].toString() != options.getFingerprint() || json["hash"].toString() != hash.toString())
        return std::nullopt;

    dsp::analysis::TrackAnalysis a;
    const auto bpm = number(json, "bpm");
    const auto tempoConfidence = number(json, "tempoConfidence");
    const auto firstBeat = number(json, "firstBeatSeconds");
    const auto downbeatFromAccents = boolean(json, "downbeatFromAccents");
    const auto downbeatConfidence = number(json, "downbeatConfidence");
    const auto audioStart = number(json, "audioStartSeconds");
    const auto keyConfidence = number(json, "keyConfidence");
    const auto beatTimes = json["beatTimes"].isString() ? decodeTimes(json["beatTimes"].toString()) : std::nullopt;
    const auto trackedBeatTimes =
        json["trackedBeatTimes"].isString() ? decodeTimes(json["trackedBeatTimes"].toString()) : std::nullopt;
    const auto transientTimes =
        json["transientTimes"].isString() ? decodeTimes(json["transientTimes"].toString()) : std::nullopt;
    const auto* candidates = json["tempoCandidates"].getArray();
    if (!bpm || *bpm < 0.0 || !tempoConfidence || !firstBeat || !downbeatFromAccents || !downbeatConfidence ||
        !audioStart || !keyConfidence || !beatTimes || !trackedBeatTimes || !transientTimes || candidates == nullptr)
        return std::nullopt;

    a.bpm = *bpm;
    a.tempoConfidence = *tempoConfidence;
    a.firstBeatSeconds = *firstBeat;
    a.beatTimes = std::move(*beatTimes);
    a.trackedBeatTimes = std::move(*trackedBeatTimes);
    a.transientTimes = std::move(*transientTimes);
    a.downbeatFromAccents = *downbeatFromAccents;
    a.downbeatConfidence = *downbeatConfidence;
    a.audioStartSeconds = *audioStart;
    a.keyConfidence = *keyConfidence;

    for (const auto& c : *candidates)
    {
        const auto* pair = c.getArray();
        if (pair == nullptr || pair->size() != 2)
            return std::nullopt;
        const auto& candidateBpm = pair->getReference(0);
        const auto& score = pair->getReference(1);
        if (!(candidateBpm.isDouble() || candidateBpm.isInt() || candidateBpm.isInt64()) ||
            !(score.isDouble() || score.isInt() || score.isInt64()))
            return std::nullopt;
        a.tempoCandidates.push_back({static_cast<double>(candidateBpm), static_cast<double>(score)});
    }

    if (json.hasProperty("key"))
    {
        const auto& key = json["key"];
        const auto tonic = integer(key, "tonic");
        const auto minor = boolean(key, "minor");
        if (!tonic || !minor || *tonic < 0 || *tonic > 11)
            return std::nullopt;
        a.key = dsp::analysis::MusicalKey{*tonic, *minor};
    }
    return a;
}

std::optional<dsp::analysis::TrackAnalysis> AnalysisCache::load(const ContentHash& hash,
                                                                const dsp::analysis::AnalysisOptions& options) const
{
    const juce::ScopedLock sl(lock);
    const auto file = getFileFor(hash, options);
    if (!file.existsAsFile())
        return std::nullopt;

    auto analysis = deserialise(file.loadFileAsString(), hash, options);
    if (!analysis)
    {
        file.deleteFile(); // damaged or from another version: the track will be analysed again
        return std::nullopt;
    }
    file.setLastModificationTime(juce::Time::getCurrentTime()); // most recently used
    return analysis;
}

juce::Result AnalysisCache::save(const ContentHash& hash, const dsp::analysis::TrackAnalysis& analysis,
                                 const dsp::analysis::AnalysisOptions& options) const
{
    const juce::ScopedLock sl(lock);
    const auto result = AtomicFileWriter::writeText(getFileFor(hash, options), serialise(hash, analysis, options));
    if (result.wasOk())
        prune();
    return result;
}

void AnalysisCache::prune() const
{
    const juce::ScopedLock sl(lock);

    struct Entry
    {
        juce::File file;
        juce::int64 size;
        juce::Time used;
    };
    std::vector<Entry> entries;
    juce::int64 total = 0;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + fileExtension))
    {
        entries.push_back({file, file.getSize(), file.getLastModificationTime()});
        total += entries.back().size;
    }
    if (total <= maxBytes)
        return;

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.used < b.used; });
    for (const auto& entry : entries)
    {
        if (total <= maxBytes)
            break;
        if (entry.file.deleteFile())
            total -= entry.size;
    }
}

} // namespace gedit::io
