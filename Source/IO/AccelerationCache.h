/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include <juce_core/juce_core.h>

#include <optional>

namespace gedit::io
{

/** The files behind GPU acceleration, one set per model file (keyed by its SHA-256):
    - "Decisions/<key>.json": which execution provider the on-device benchmark chose for the model
      (ai::ProviderSelector reads and writes it; to io it is just JSON).
    - "CoreML/<key>/": Core ML's compiled copy of the model, so it is compiled once.

    By default all of it lives in "GEdit Studio Caches/Acceleration" next to the settings file
    (~/Library/Application Support on macOS), beside the app's other caches. Deleting any of it is
    always safe: the benchmark and the compile simply run again.

    Writes go through io::AtomicFileWriter. Cheap to construct; holds only the folder. Any thread
    except the audio thread; two writes of the same key at once aren't supported. */
class AccelerationCache
{
public:
    /** Uses getDefaultFolder(). Any thread. */
    AccelerationCache();

    /** Uses `folder` instead (tests). Any thread. */
    explicit AccelerationCache(const juce::File& folder);

    /** "GEdit Studio Caches/Acceleration" next to the settings file. Any thread. */
    static juce::File getDefaultFolder();

    /** True if `key` can name a cache entry: a non-empty name of up to 128 letters, digits, '-' and
        '_' (a lowercase hex SHA-256 always is). Any thread. */
    static bool isValidKey(const juce::String& key);

    /** The folder everything is kept in. Any thread. */
    const juce::File& getFolder() const noexcept { return folder; }

    /** The decision file of `key`: "<folder>/Decisions/<key>.json". Any thread. */
    juce::File getDecisionFile(const juce::String& key) const;

    /** Core ML's cache folder for `key`: "<folder>/CoreML/<key>" (not created here). Any thread. */
    juce::File getCoreMLCacheFolder(const juce::String& key) const;

    /** Creates getCoreMLCacheFolder(`key`) if it doesn't exist yet, so Core ML can write its compiled
        model there. */
    juce::Result createCoreMLCacheFolder(const juce::String& key) const;

    /** The decision stored for `key`, parsed, or nullopt if there is none, the key isn't valid or the
        file isn't a JSON object. */
    std::optional<juce::var> readDecision(const juce::String& key) const;

    /** Stores `decision` (a JSON object) for `key`, atomically. */
    juce::Result writeDecision(const juce::String& key, const juce::var& decision) const;

    /** Deletes the decision of `key` and its Core ML cache, so the next use benchmarks and compiles
        again. Ok if there was nothing to delete. */
    juce::Result clear(const juce::String& key) const;

private:
    juce::File folder;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AccelerationCache)
};

} // namespace gedit::io
