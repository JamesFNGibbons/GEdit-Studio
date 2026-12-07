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

#pragma once

#include "IO/ContentHash.h"
#include "IO/Peaks/PeakData.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace gedit::io
{

/** Waveform peaks saved on disk, one file per audio file content (io::ContentHash), so a file's
    waveform appears instantly the next time it is opened.

    Location: `<folder>/<hash>.geditpeaks`, where the folder defaults to "GEdit Studio Peaks" next to
    the app's settings file (~/Library/Application Support on macOS); tests pass their own.

    File format (version 1, little-endian):
      - magic "GEPK", uint32 version
      - 32-byte SHA-256 digest and int64 byte size of the audio file (its ContentHash)
      - float64 sample rate, uint32 channels, int64 length in samples
      - uint32 level count, then per level: uint32 samples per peak, int64 peak count
      - every level's values in order (int16: per peak, per channel, min then max)
      - uint64 FNV-1a hash of every byte before it
    A file with another magic or version, another hash, sizes that don't add up, an unexpected level
    layout or a bad checksum is rejected (and deleted) and the peaks are built again.

    Size limit: when a save takes the folder over getMaxBytes() (default 1 GiB, about 75 hours of
    44.1 kHz stereo), the least recently used files are deleted until it fits. Loading a file marks
    it as used (its modification time is set to now).

    Writes go through AtomicFileWriter. Every method may be called from any thread except the audio
    thread; one lock serialises them. */
class PeakCache
{
public:
    static constexpr juce::uint32 formatVersion = 1;
    static constexpr const char* fileExtension = ".geditpeaks";
    static constexpr juce::int64 defaultMaxBytes = juce::int64(1) << 30;

    /** Any thread. */
    explicit PeakCache(const juce::File& folder = getDefaultFolder(), juce::int64 maxBytes = defaultMaxBytes);

    /** "GEdit Studio Peaks" next to the settings file. Any thread. */
    static juce::File getDefaultFolder();

    const juce::File& getFolder() const noexcept { return folder; }
    juce::int64 getMaxBytes() const noexcept { return maxBytes; }

    /** Where the peaks of content `hash` live (whether or not the file exists). */
    juce::File getFileFor(const ContentHash& hash) const;

    /** The cached, complete peaks for `hash`, or nullptr if there are none or the file is unusable
        (unusable files are deleted). */
    std::shared_ptr<const PeakData> load(const ContentHash& hash) const;

    /** Saves complete `peaks` for `hash`, then prunes the folder to the size limit. */
    juce::Result save(const ContentHash& hash, const PeakData& peaks) const;

    /** Deletes least recently used files until the folder holds at most getMaxBytes(). */
    void prune() const;

    /** The file format, in memory: used by load() and save(), public for tests. */
    static juce::MemoryBlock serialise(const ContentHash& hash, const PeakData& peaks);
    /** Parses serialise()'s output for `hash`; nullptr if it is damaged, another version or for
        other content. */
    static std::shared_ptr<const PeakData> deserialise(const juce::MemoryBlock& data, const ContentHash& hash);

private:
    juce::File folder;
    juce::int64 maxBytes;
    mutable juce::CriticalSection lock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PeakCache)
};

} // namespace gedit::io
