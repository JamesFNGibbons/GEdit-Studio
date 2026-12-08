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

#include "Detail/TestHelpers.h"

#include <cmath>
#include <vector>

namespace gedit::io
{

class AnalysisCacheTests : public juce::UnitTest
{
public:
    AnalysisCacheTests() : juce::UnitTest("AnalysisCache", "GEdit") {}

    static dsp::analysis::TrackAnalysis makeAnalysis(double bpm = 124.00987654321012)
    {
        dsp::analysis::TrackAnalysis a;
        a.bpm = bpm;
        a.tempoConfidence = 0.0123456789012345;
        a.tempoCandidates = {{bpm, 1.0}, {bpm * 0.5, 0.61803398874989}, {bpm * 2.0, 1.0e-7}};
        a.firstBeatSeconds = 0.4865079365079365;
        if (bpm > 0.0)
            for (int i = 0; i < 600; ++i)
                a.beatTimes.push_back(a.firstBeatSeconds - 60.0 / bpm + i * 60.0 / bpm);
        if (bpm > 0.0)
            for (int i = 0; i < 300; ++i)
                a.trackedBeatTimes.push_back(a.firstBeatSeconds + i * 60.0 / bpm + 0.001 * std::sin(i * 0.1));
        a.transientTimes = {0.0123456789, 0.25, 1.0 / 3.0, 7.77};
        a.downbeatFromAccents = true;
        a.downbeatConfidence = 0.3333333333333333;
        a.audioStartSeconds = 0.011609977324263039;
        a.key = dsp::analysis::MusicalKey{9, true};
        a.keyConfidence = 0.4142135623730951;
        return a;
    }

    void expectSame(const dsp::analysis::TrackAnalysis& a, const dsp::analysis::TrackAnalysis& b)
    {
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // the round trip must be exact
        expect(a.bpm == b.bpm, juce::String(a.bpm, 17) + " vs " + juce::String(b.bpm, 17));
        expect(a.tempoConfidence == b.tempoConfidence);
        expect(a.tempoCandidates.size() == b.tempoCandidates.size());
        for (size_t i = 0; i < std::min(a.tempoCandidates.size(), b.tempoCandidates.size()); ++i)
            expect(a.tempoCandidates[i].bpm == b.tempoCandidates[i].bpm &&
                   a.tempoCandidates[i].score == b.tempoCandidates[i].score);
        expect(a.firstBeatSeconds == b.firstBeatSeconds);
        expect(a.beatTimes == b.beatTimes);
        expect(a.trackedBeatTimes == b.trackedBeatTimes);
        expect(a.transientTimes == b.transientTimes);
        expect(a.downbeatFromAccents == b.downbeatFromAccents);
        expect(a.downbeatConfidence == b.downbeatConfidence);
        expect(a.audioStartSeconds == b.audioStartSeconds);
        expect(a.key == b.key);
        expect(a.keyConfidence == b.keyConfidence);
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
    }

    void runTest() override
    {
        const auto hash = ContentHash::ofData("track one", 9);
        const auto otherHash = ContentHash::ofData("track two", 9);
        const dsp::analysis::AnalysisOptions options;

        beginTest("An analysis round-trips exactly, with and without a key");
        {
            const auto analysis = makeAnalysis();
            const auto back =
                AnalysisCache::deserialise(AnalysisCache::serialise(hash, analysis, options), hash, options);
            expect(back.has_value());
            if (back)
                expectSame(analysis, *back);

            auto noKey = makeAnalysis(0.0);
            noKey.key.reset();
            noKey.keyConfidence = 0.0;
            noKey.tempoCandidates.clear();
            const auto backNoKey =
                AnalysisCache::deserialise(AnalysisCache::serialise(hash, noKey, options), hash, options);
            expect(backNoKey.has_value());
            if (backNoKey)
                expectSame(noKey, *backNoKey);
        }

        beginTest("Saves and loads through the folder, creating it; misses for other content or options");
        {
            TestDirectory dir;
            const AnalysisCache cache(dir.getChild("nested").getChildFile("Analysis"));
            expect(!cache.load(hash).has_value());
            expect(cache.save(hash, makeAnalysis()).wasOk());
            expect(cache.getFileFor(hash).existsAsFile());
            const auto loaded = cache.load(hash);
            expect(loaded.has_value());
            if (loaded)
                expectSame(makeAnalysis(), *loaded);

            expect(!cache.load(otherHash).has_value());
            auto otherOptions = options;
            otherOptions.keyProfile = dsp::analysis::KeyProfile::temperley;
            expect(!cache.load(hash, otherOptions).has_value());
            expect(cache.getFileFor(hash).existsAsFile()); // a miss for other options leaves the entry alone
        }

        beginTest("The analyser version and the options are part of the key");
        {
            const auto key = AnalysisCache::makeKey(hash, options);
            expect(key.startsWith(hash.toString()));
            expect(key.contains("-a" + juce::String(dsp::analysis::analyserVersion) + "-"));
            expect(key != AnalysisCache::makeKey(hash, options, dsp::analysis::analyserVersion + 1));
            auto otherOptions = options;
            otherOptions.tempo.maxBpm = 200.0;
            expect(key != AnalysisCache::makeKey(hash, otherOptions));
            expect(options.getFingerprint() == dsp::analysis::AnalysisOptions{}.getFingerprint());
            expect(AnalysisCache::makeKey(otherHash, options) != key);
        }

        beginTest("An entry from another analyser version is rejected and deleted");
        {
            TestDirectory dir;
            const AnalysisCache cache(dir.get());
            const auto file = cache.getFileFor(hash);
            expect(file.replaceWithText(
                AnalysisCache::serialise(hash, makeAnalysis(), options, dsp::analysis::analyserVersion + 1)));
            expect(!cache.load(hash).has_value());
            expect(!file.exists());
        }

        beginTest("Corrupt entries are rejected and deleted");
        {
            TestDirectory dir;
            const AnalysisCache cache(dir.get());
            const auto good = AnalysisCache::serialise(hash, makeAnalysis(), options);
            expect(good.contains("\"tonic\": 9") && good.contains("\"formatVersion\": 1"), good.substring(0, 300));

            juce::StringArray damaged;
            damaged.add(good.substring(0, good.length() / 2));                         // truncated
            damaged.add("not json at all");                                            // garbage
            damaged.add("[]");                                                         // not an object
            damaged.add(good.replace("\"bpm\"", "\"beats\""));                         // a missing field
            damaged.add(good.replace("\"tonic\": 9", "\"tonic\": 14"));                // an impossible key
            damaged.add(good.replace("gedit-analysis", "gedit-something"));            // another format
            damaged.add(good.replace("\"formatVersion\": 1", "\"formatVersion\": 2")); // a newer format
            damaged.add(AnalysisCache::serialise(otherHash, makeAnalysis(), options)); // another file's entry

            for (const auto& text : damaged)
            {
                expect(!AnalysisCache::deserialise(text, hash, options).has_value(), text.substring(0, 80));
                const auto file = cache.getFileFor(hash);
                expect(file.replaceWithText(text));
                expect(!cache.load(hash).has_value());
                expect(!file.exists());
            }

            // Beat times that aren't base64 of whole doubles.
            auto json = juce::JSON::parse(good);
            json.getDynamicObject()->setProperty("beatTimes", "AAAA");
            expect(!AnalysisCache::deserialise(juce::JSON::toString(json), hash, options).has_value());
        }

        beginTest("Pruning deletes the least recently used entries beyond the size limit");
        {
            TestDirectory dir;
            const auto entryBytes = AnalysisCache::serialise(hash, makeAnalysis(), options).getNumBytesAsUTF8();
            // Room for three entries, not four.
            const AnalysisCache cache(dir.get(), static_cast<juce::int64>(entryBytes * 3 + entryBytes / 2));

            std::vector<ContentHash> hashes;
            for (int i = 0; i < 3; ++i)
            {
                const auto name = "track " + juce::String(i);
                hashes.push_back(ContentHash::ofData(name.toRawUTF8(), name.getNumBytesAsUTF8()));
                expect(cache.save(hashes.back(), makeAnalysis()).wasOk());
                cache.getFileFor(hashes.back())
                    .setLastModificationTime(juce::Time::getCurrentTime() - juce::RelativeTime::hours(3 - i));
            }
            expect(cache.load(hashes[0]).has_value()); // the oldest is used again: now the newest

            const auto fourth = ContentHash::ofData("track 3", 7);
            expect(cache.save(fourth, makeAnalysis()).wasOk());
            expect(cache.getFileFor(hashes[0]).existsAsFile());
            expect(!cache.getFileFor(hashes[1]).existsAsFile()); // least recently used
            expect(cache.getFileFor(hashes[2]).existsAsFile());
            expect(cache.getFileFor(fourth).existsAsFile());
        }

        beginTest("The default folder sits next to the settings file");
        {
            expect(AnalysisCache::getDefaultFolder().getFileName() == "GEdit Studio Analysis");
            expect(AnalysisCache::getDefaultFolder().getParentDirectory() ==
                   AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory());
        }
    }
};

static AnalysisCacheTests analysisCacheTests;

} // namespace gedit::io
