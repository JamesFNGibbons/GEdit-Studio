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

#pragma once

#include "DSP/Analysis/TrackAnalyser.h"
#include "IO/ContentHash.h"

#include <juce_core/juce_core.h>

#include <optional>

namespace gedit::io
{

/** Track analysis results (tempo, beat grid, key) saved on disk, one small JSON file per audio file content
    (io::ContentHash) and analyser version, so a file is never analysed twice.

    Location: `<folder>/<key>.json`, where the folder defaults to "GEdit Studio Analysis" next to the app's settings
    file (~/Library/Application Support on macOS); tests pass their own. The key (makeKey) is the content hash, the
    analyser version (dsp::analysis::analyserVersion) and the analysis options' fingerprint, e.g.
    `<64 hex>-<size>-a1-<16 hex>`. A new analyser version or other options therefore never see old results.

    File format (UTF-8 JSON, formatVersion 1):
      - `format` "gedit-analysis", `formatVersion`, `analyserVersion`, `options` (fingerprint), `hash` (ContentHash)
      - `bpm`, `tempoConfidence`, `tempoCandidates` ([[bpm, score], ...]), `firstBeatSeconds`,
        `downbeatFromAccents`, `downbeatConfidence`, `audioStartSeconds`
      - `beatTimes`: the beat times as base64 of little-endian float64s (compact, exact)
      - `trackedBeatTimes` and `transientTimes` (analyser version 2): the drift-following beats and the
        transients, encoded the same way
      - `key` ({`tonic` 0..11, `minor`}) and `keyConfidence`, when a key was found
    An entry with another format, version, hash or options, a missing field or a bad value is rejected (and deleted),
    and the track is analysed again.

    Size limit: when a save takes the folder over getMaxBytes() (default 64 MiB; an entry is about 10 kB for a
    5-minute track, so several thousand tracks), the least recently used entries are deleted until it fits. Loading
    an entry marks it as used (its modification time is set to now).

    Writes go through AtomicFileWriter. Every method may be called from any thread except the audio thread; one
    lock serialises them. */
class AnalysisCache
{
public:
    static constexpr int formatVersion = 1;
    static constexpr const char* formatName = "gedit-analysis";
    static constexpr const char* fileExtension = ".json";
    static constexpr juce::int64 defaultMaxBytes = juce::int64(64) << 20;

    /** Any thread. */
    explicit AnalysisCache(const juce::File& folder = getDefaultFolder(), juce::int64 maxBytes = defaultMaxBytes);

    /** "GEdit Studio Analysis" next to the settings file. Any thread. */
    static juce::File getDefaultFolder();

    const juce::File& getFolder() const noexcept { return folder; }
    juce::int64 getMaxBytes() const noexcept { return maxBytes; }

    /** The cache key for content `hash` analysed with `options` by analyser `version`; safe in file names.
        Any thread. */
    static juce::String makeKey(const ContentHash& hash, const dsp::analysis::AnalysisOptions& options,
                                int version = dsp::analysis::analyserVersion);

    /** Where the entry for `hash` and `options` lives (whether or not it exists). Any thread. */
    juce::File getFileFor(const ContentHash& hash, const dsp::analysis::AnalysisOptions& options = {}) const;

    /** The cached analysis of `hash` with `options` by the current analyser, or nullopt if there is none or the
        entry is unusable (unusable entries are deleted). Any thread except the audio thread. */
    std::optional<dsp::analysis::TrackAnalysis> load(const ContentHash& hash,
                                                     const dsp::analysis::AnalysisOptions& options = {}) const;

    /** Saves `analysis` of `hash` with `options`, then prunes the folder to the size limit. Any thread except the
        audio thread. */
    juce::Result save(const ContentHash& hash, const dsp::analysis::TrackAnalysis& analysis,
                      const dsp::analysis::AnalysisOptions& options = {}) const;

    /** Deletes least recently used entries until the folder holds at most getMaxBytes(). Any thread except the
        audio thread. */
    void prune() const;

    /** The entry format, in memory: used by load() and save(), public for tests. Any thread. */
    static juce::String serialise(const ContentHash& hash, const dsp::analysis::TrackAnalysis& analysis,
                                  const dsp::analysis::AnalysisOptions& options,
                                  int version = dsp::analysis::analyserVersion);
    /** Parses serialise()'s output; nullopt if it is damaged, from another format or analyser version, or for other
        content or options. Any thread. */
    static std::optional<dsp::analysis::TrackAnalysis> deserialise(const juce::String& json, const ContentHash& hash,
                                                                   const dsp::analysis::AnalysisOptions& options);

private:
    juce::File folder;
    juce::int64 maxBytes;
    mutable juce::CriticalSection lock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AnalysisCache)
};

} // namespace gedit::io
