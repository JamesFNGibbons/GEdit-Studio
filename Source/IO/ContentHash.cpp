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

#include "IO/ContentHash.h"

#include <juce_cryptography/juce_cryptography.h>

#include <cstring>

namespace gedit::io
{

namespace
{
/** Hashes the message described in the header: the head, the tail, then the size. */
ContentHash hashParts(const void* head, size_t headBytes, const void* tail, size_t tailBytes, juce::int64 size)
{
    juce::MemoryBlock message(head, headBytes);
    message.append(tail, tailBytes);
    const auto littleEndianSize = juce::ByteOrder::swapIfBigEndian(static_cast<juce::uint64>(size));
    message.append(&littleEndianSize, sizeof(littleEndianSize));

    const auto raw = juce::SHA256(message).getRawData();
    ContentHash::Digest digest{};
    jassert(raw.getSize() == digest.size());
    std::memcpy(digest.data(), raw.getData(), digest.size());
    return {digest, size};
}
} // namespace

std::optional<ContentHash> ContentHash::ofFile(const juce::File& file)
{
    juce::FileInputStream in(file);
    if (!in.openedOk())
        return std::nullopt;

    const auto size = in.getTotalLength();
    if (size < 0)
        return std::nullopt;

    const auto edge = juce::jmin(size, edgeBytes);
    juce::HeapBlock<char> head(static_cast<size_t>(edge) + 1), tail(static_cast<size_t>(edge) + 1);
    const auto edgeInt = static_cast<int>(edge);
    if (in.read(head.get(), edgeInt) != edgeInt)
        return std::nullopt;
    if (!in.setPosition(size - edge) || in.read(tail.get(), edgeInt) != edgeInt)
        return std::nullopt;

    return hashParts(head.get(), static_cast<size_t>(edge), tail.get(), static_cast<size_t>(edge), size);
}

ContentHash ContentHash::ofData(const void* data, size_t numBytes)
{
    const auto size = static_cast<juce::int64>(numBytes);
    const auto edge = static_cast<size_t>(juce::jmin(size, edgeBytes));
    const auto* bytesIn = static_cast<const char*>(data);
    return hashParts(bytesIn, edge, bytesIn + (numBytes - edge), edge, size);
}

std::optional<ContentHash> ContentHash::fromString(const juce::String& text)
{
    const auto dash = text.indexOfChar('-');
    if (dash != static_cast<int>(digestSize * 2))
        return std::nullopt;

    const auto hex = text.substring(0, dash);
    const auto sizeText = text.substring(dash + 1);
    if (!hex.containsOnly("0123456789abcdef") || sizeText.isEmpty() || sizeText.length() > 18 ||
        !sizeText.containsOnly("0123456789"))
        return std::nullopt;

    Digest digest{};
    for (size_t i = 0; i < digestSize; ++i)
    {
        const auto at = static_cast<int>(i * 2);
        digest[i] = static_cast<std::uint8_t>(hex.substring(at, at + 2).getHexValue32());
    }
    return ContentHash(digest, sizeText.getLargeIntValue());
}

juce::String ContentHash::toString() const
{
    return juce::String::toHexString(bytes.data(), static_cast<int>(bytes.size()), 0) + "-" + juce::String(size);
}

} // namespace gedit::io
