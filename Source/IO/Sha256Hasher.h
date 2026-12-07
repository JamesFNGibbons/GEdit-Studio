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

namespace gedit::io
{

/** An incremental SHA-256 (FIPS 180-4): feed it data in pieces as it streams in, then ask for the
    digest. juce::SHA256 only hashes a whole block or stream at once, so the Downloader uses this to
    hash a model while it downloads instead of reading it all back afterwards.

    Plain value, no allocation after construction. One thread at a time. */
class Sha256Hasher
{
public:
    Sha256Hasher();

    /** Adds `numBytes` bytes. Must not be called after getHexDigest(). */
    void update(const void* data, size_t numBytes) noexcept;

    /** Finishes the hash and returns it as 64 lowercase hex characters. Call once. */
    juce::String getHexDigest();

    /** The lowercase hex SHA-256 of `numBytes` bytes. */
    static juce::String hash(const void* data, size_t numBytes);

private:
    void processBlock(const uint8_t* block) noexcept;

    std::array<uint32_t, 8> state{};
    std::array<uint8_t, 64> buffer{};
    size_t bufferedBytes = 0;
    uint64_t totalBytes = 0;
    bool finished = false;
};

} // namespace gedit::io
