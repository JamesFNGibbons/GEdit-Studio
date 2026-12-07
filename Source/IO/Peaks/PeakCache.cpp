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

#include "IO/Peaks/PeakCache.h"

#include "IO/AppSettings.h"
#include "IO/AtomicFileWriter.h"

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <vector>

namespace gedit::io
{

namespace
{
constexpr char magic[4] = {'G', 'E', 'P', 'K'};

juce::uint64 fnv1a(const void* data, size_t numBytes) noexcept
{
    auto hash = static_cast<juce::uint64>(14695981039346656037ull);
    const auto* bytes = static_cast<const juce::uint8*>(data);
    for (size_t i = 0; i < numBytes; ++i)
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/** Appends little-endian values to a MemoryBlock. */
struct Writer
{
    juce::MemoryBlock& block;

    template <typename T>
    void put(T value)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            juce::uint64 bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            put<juce::uint64>(bits);
        }
        else
        {
            if constexpr (sizeof(T) > 1)
                value = static_cast<T>(juce::ByteOrder::swapIfBigEndian(static_cast<std::make_unsigned_t<T>>(value)));
            block.append(&value, sizeof(value));
        }
    }
};

/** Reads little-endian values from a byte range; any read past the end fails it for good. */
struct Reader
{
    const juce::uint8* data;
    size_t size;
    size_t position = 0;
    bool ok = true;

    bool take(void* dest, size_t n)
    {
        if (!ok || size - position < n)
            return ok = false;
        std::memcpy(dest, data + position, n);
        position += n;
        return true;
    }

    template <typename T>
    T get()
    {
        T value{};
        if constexpr (std::is_floating_point_v<T>)
        {
            juce::uint64 bits = 0;
            take(&bits, sizeof(bits));
            bits = juce::ByteOrder::swapIfBigEndian(bits);
            std::memcpy(&value, &bits, sizeof(value));
        }
        else
        {
            take(&value, sizeof(value));
            if constexpr (sizeof(T) > 1)
                value = static_cast<T>(juce::ByteOrder::swapIfBigEndian(static_cast<std::make_unsigned_t<T>>(value)));
        }
        return value;
    }
};
} // namespace

PeakCache::PeakCache(const juce::File& f, juce::int64 limit) : folder(f), maxBytes(limit) {}

juce::File PeakCache::getDefaultFolder()
{
    return AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory().getChildFile("GEdit Studio Peaks");
}

juce::File PeakCache::getFileFor(const ContentHash& hash) const
{
    return folder.getChildFile(hash.toString() + fileExtension);
}

juce::MemoryBlock PeakCache::serialise(const ContentHash& hash, const PeakData& peaks)
{
    // MemoryBlock can't reserve without changing its size, so append to an empty one.
    juce::MemoryBlock block;
    Writer w{block};
    block.append(magic, sizeof(magic));
    w.put<juce::uint32>(formatVersion);
    block.append(hash.getDigest().data(), hash.getDigest().size());
    w.put<juce::int64>(hash.getFileSize());
    w.put<double>(peaks.getSampleRate());
    w.put<juce::uint32>(static_cast<juce::uint32>(peaks.getNumChannels()));
    w.put<juce::int64>(peaks.getLengthSamples());
    w.put<juce::uint32>(PeakData::numLevels);
    for (int level = 0; level < PeakData::numLevels; ++level)
    {
        w.put<juce::uint32>(static_cast<juce::uint32>(PeakData::levelSamplesPerPeak[static_cast<size_t>(level)]));
        w.put<juce::int64>(peaks.getNumPeaks(level));
    }
    for (int level = 0; level < PeakData::numLevels; ++level)
    {
        const auto& values = peaks.getLevel(level);
#if JUCE_LITTLE_ENDIAN
        block.append(values.data(), values.size() * sizeof(std::int16_t));
#else
        for (auto v : values)
            w.put<std::int16_t>(v);
#endif
    }
    w.put<juce::uint64>(fnv1a(block.getData(), block.getSize()));
    return block;
}

std::shared_ptr<const PeakData> PeakCache::deserialise(const juce::MemoryBlock& block, const ContentHash& hash)
{
    if (block.getSize() < sizeof(magic) + 8)
        return nullptr;

    const auto* bytes = static_cast<const juce::uint8*>(block.getData());
    const auto bodySize = block.getSize() - sizeof(juce::uint64);
    Reader checksum{bytes + bodySize, sizeof(juce::uint64)};
    if (checksum.get<juce::uint64>() != fnv1a(bytes, bodySize))
        return nullptr;

    Reader r{bytes, bodySize};
    char fileMagic[4] = {};
    r.take(fileMagic, sizeof(fileMagic));
    if (!r.ok || std::memcmp(fileMagic, magic, sizeof(magic)) != 0 || r.get<juce::uint32>() != formatVersion)
        return nullptr;

    ContentHash::Digest digest{};
    r.take(digest.data(), digest.size());
    const auto fileSize = r.get<juce::int64>();
    if (!r.ok || !(ContentHash(digest, fileSize) == hash))
        return nullptr;

    const auto sampleRate = r.get<double>();
    const auto numChannels = static_cast<int>(r.get<juce::uint32>());
    const auto length = r.get<juce::int64>();
    if (!r.ok || !(sampleRate > 0.0 && sampleRate < 1.0e7) || numChannels < 1 || numChannels > PeakData::maxChannels ||
        length <= 0 || r.get<juce::uint32>() != PeakData::numLevels)
        return nullptr;

    auto peaks = std::make_shared<PeakData>(sampleRate, numChannels, length);
    std::array<juce::int64, PeakData::numLevels> counts{};
    for (int level = 0; level < PeakData::numLevels; ++level)
    {
        const auto spp = r.get<juce::uint32>();
        counts[static_cast<size_t>(level)] = r.get<juce::int64>();
        if (!r.ok || spp != static_cast<juce::uint32>(PeakData::levelSamplesPerPeak[static_cast<size_t>(level)]) ||
            counts[static_cast<size_t>(level)] != peaks->getExpectedPeaks(level))
            return nullptr;
    }

    for (int level = 0; level < PeakData::numLevels; ++level)
    {
        const auto numValues = static_cast<size_t>(counts[static_cast<size_t>(level)] * numChannels * 2);
        if ((bodySize - r.position) / sizeof(std::int16_t) < numValues)
            return nullptr; // truncated: check before allocating
        auto& values = peaks->getLevel(level);
        values.resize(numValues);
        if (!r.take(values.data(), numValues * sizeof(std::int16_t)))
            return nullptr;
#if !JUCE_LITTLE_ENDIAN
        for (auto& v : values)
            v = static_cast<std::int16_t>(juce::ByteOrder::swap(static_cast<juce::uint16>(v)));
#endif
    }
    if (r.position != bodySize)
        return nullptr;

    peaks->setReadySamples(length);
    return peaks;
}

std::shared_ptr<const PeakData> PeakCache::load(const ContentHash& hash) const
{
    const juce::ScopedLock sl(lock);
    const auto file = getFileFor(hash);
    if (!file.existsAsFile())
        return nullptr;

    juce::MemoryBlock block;
    auto peaks = file.loadFileAsData(block) ? deserialise(block, hash) : nullptr;
    if (peaks == nullptr)
    {
        file.deleteFile(); // damaged or from another version: it will be built again
        return nullptr;
    }
    file.setLastModificationTime(juce::Time::getCurrentTime()); // most recently used
    return peaks;
}

juce::Result PeakCache::save(const ContentHash& hash, const PeakData& peaks) const
{
    if (!peaks.isComplete() || peaks.isApproximate())
        return juce::Result::fail("The waveform is not complete.");

    const juce::ScopedLock sl(lock);
    const auto result = AtomicFileWriter::writeBinary(getFileFor(hash), serialise(hash, peaks));
    if (result.wasOk())
        prune();
    return result;
}

void PeakCache::prune() const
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
