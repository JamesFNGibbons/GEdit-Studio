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

#include <juce_core/juce_core.h>

#include <array>
#include <cstdint>
#include <optional>

namespace gedit::io
{

/** A fast identity for a file's contents, for keying caches of things derived from a file (waveform
    peaks, analysis, stems), so a renamed, moved or copied file still finds its cached data.

    It is the SHA-256 (juce::SHA256) of the file's first edgeBytes, its last edgeBytes and its size in
    bytes (8 bytes, little-endian); the size is kept alongside. Reading at most 2 MB keeps it cheap even
    for hour-long WAVs. It doesn't depend on the path or the modification time. The trade-off: a change
    in the middle of a large file that keeps its size isn't noticed, which is acceptable for audio
    (re-exports and re-encodes change the header, the ends or the size).

    A small value type: copyable, comparable, usable as a map key. ofFile() reads the file, so call it
    on a background thread for anything the UI waits on. Any thread except the audio thread. */
class ContentHash
{
public:
    /** How much of each end of the file is hashed. */
    static constexpr juce::int64 edgeBytes = 1024 * 1024;
    /** Length of the digest in bytes. */
    static constexpr size_t digestSize = 32;

    using Digest = std::array<std::uint8_t, digestSize>;

    /** An all-zero placeholder; real hashes come from ofFile(), ofData() or fromString(). Any thread. */
    ContentHash() = default;
    /** Any thread. */
    ContentHash(const Digest& digest, juce::int64 fileSize) noexcept : bytes(digest), size(fileSize) {}

    /** Hashes `file`, or returns nullopt if it doesn't exist or can't be read. Any thread except the
        audio thread. */
    static std::optional<ContentHash> ofFile(const juce::File& file);

    /** Hashes data in memory exactly as ofFile() hashes a file holding it. Any thread. */
    static ContentHash ofData(const void* data, size_t numBytes);

    /** Parses toString()'s output, or returns nullopt if it isn't one. Any thread. */
    static std::optional<ContentHash> fromString(const juce::String& text);

    /** 64 lower-case hex digits of the digest, '-', then the size in decimal; safe in file names.
        Any thread. */
    juce::String toString() const;

    /** The SHA-256 digest. Any thread. */
    const Digest& getDigest() const noexcept { return bytes; }

    /** Size of the hashed file in bytes. Any thread. */
    juce::int64 getFileSize() const noexcept { return size; }

    bool operator==(const ContentHash& other) const noexcept = default;
    bool operator<(const ContentHash& other) const noexcept
    {
        return bytes != other.bytes ? bytes < other.bytes : size < other.size;
    }

private:
    Digest bytes{};
    juce::int64 size = 0;
};

} // namespace gedit::io
