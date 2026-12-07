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

#include "IO/Peaks/PeakBuilder.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class PeakCacheTests : public juce::UnitTest
{
public:
    PeakCacheTests() : juce::UnitTest("PeakCache", "GEdit") {}

    static PeakData makePeaks(int channels, int length, double rate = 44100.0)
    {
        const auto buffer = makeSines({110.0, 330.0}, length, rate, 0.8f);
        PeakBuilder builder(rate, channels, length);
        const float* pointers[2] = {buffer.getReadPointer(0), buffer.getReadPointer(1)};
        builder.process(pointers, length);
        builder.finish();
        return builder.take();
    }

    static ContentHash makeHash(const juce::String& text)
    {
        return ContentHash::ofData(text.toRawUTF8(), text.getNumBytesAsUTF8());
    }

    static bool samePeaks(const PeakData& a, const PeakData& b)
    {
        if (!juce::exactlyEqual(a.getSampleRate(), b.getSampleRate()) || a.getNumChannels() != b.getNumChannels() ||
            a.getLengthSamples() != b.getLengthSamples() || a.isComplete() != b.isComplete())
            return false;
        for (int level = 0; level < PeakData::numLevels; ++level)
            if (a.getLevel(level) != b.getLevel(level))
                return false;
        return true;
    }

    /** The format's checksum, so a test can make a well-formed file with other contents. */
    static juce::uint64 fnv1a(const void* data, size_t size)
    {
        juce::uint64 hash = 14695981039346656037ull;
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= static_cast<const juce::uint8*>(data)[i];
            hash *= 1099511628211ull;
        }
        return hash;
    }

    static void restamp(juce::MemoryBlock& block)
    {
        const auto body = block.getSize() - 8;
        const auto sum = fnv1a(block.getData(), body);
        std::memcpy(static_cast<char*>(block.getData()) + body, &sum, 8);
    }

    void runTest() override
    {
        const auto hash = makeHash("song.wav");

        beginTest("Peaks round-trip through the file format and the cache folder");
        {
            const auto peaks = makePeaks(2, 300001);
            const auto block = PeakCache::serialise(hash, peaks);
            const auto parsed = PeakCache::deserialise(block, hash);
            expect(parsed != nullptr && samePeaks(*parsed, peaks));

            TestDirectory dir;
            PeakCache cache(dir.get());
            expect(cache.load(hash) == nullptr);
            expect(cache.save(hash, peaks).wasOk());
            expect(cache.getFileFor(hash).existsAsFile());
            expect(cache.getFileFor(hash).getFileName().endsWith(PeakCache::fileExtension));
            const auto loaded = cache.load(hash);
            expect(loaded != nullptr && samePeaks(*loaded, peaks));

            const auto mono = makePeaks(1, 1000);
            expect(cache.save(makeHash("mono"), mono).wasOk());
            const auto loadedMono = cache.load(makeHash("mono"));
            expect(loadedMono != nullptr && samePeaks(*loadedMono, mono));
        }

        beginTest("Damaged, truncated, other-version and other-content files are rejected");
        {
            const auto peaks = makePeaks(2, 20000);
            const auto good = PeakCache::serialise(hash, peaks);
            expect(PeakCache::deserialise(good, makeHash("other.wav")) == nullptr);

            auto flipped = good;
            static_cast<char*>(flipped.getData())[good.getSize() / 2] ^= 0x10;
            expect(PeakCache::deserialise(flipped, hash) == nullptr);

            juce::MemoryBlock truncated(good.getData(), good.getSize() - 100);
            expect(PeakCache::deserialise(truncated, hash) == nullptr);
            expect(PeakCache::deserialise({}, hash) == nullptr);

            auto oldVersion = good; // version is the uint32 after the magic
            const juce::uint32 version = 0;
            std::memcpy(static_cast<char*>(oldVersion.getData()) + 4, &version, 4);
            restamp(oldVersion);
            expect(PeakCache::deserialise(oldVersion, hash) == nullptr);

            auto badMagic = good;
            static_cast<char*>(badMagic.getData())[0] = 'X';
            restamp(badMagic);
            expect(PeakCache::deserialise(badMagic, hash) == nullptr);

            auto restamped = good; // sanity: restamping alone keeps a file valid
            restamp(restamped);
            expect(PeakCache::deserialise(restamped, hash) != nullptr);

            // From the folder: a damaged file reads as a miss and is deleted.
            TestDirectory dir;
            PeakCache cache(dir.get());
            expect(cache.getFileFor(hash).replaceWithData(flipped.getData(), flipped.getSize()));
            expect(cache.load(hash) == nullptr);
            expect(!cache.getFileFor(hash).existsAsFile());
        }

        beginTest("Incomplete peaks aren't saved");
        {
            TestDirectory dir;
            PeakCache cache(dir.get());
            PeakBuilder builder(44100.0, 2, 10000);
            expect(cache.save(hash, *builder.snapshot()).failed());
            expectEquals(dir.getNumEntries(), 0);
        }

        beginTest("Over the size limit, the least recently used files go first");
        {
            TestDirectory dir;
            const auto peaks = makePeaks(2, 44100);
            const auto fileSize = static_cast<juce::int64>(PeakCache::serialise(hash, peaks).getSize());
            PeakCache cache(dir.get(), fileSize * 3 + fileSize / 2); // room for three

            const auto now = juce::Time::getCurrentTime();
            for (int i = 0; i < 3; ++i)
            {
                const auto h = makeHash("file" + juce::String(i));
                expect(cache.save(h, peaks).wasOk());
                cache.getFileFor(h).setLastModificationTime(now - juce::RelativeTime::hours(10 - i));
            }
            // Using file0 makes file1 the least recently used.
            expect(cache.load(makeHash("file0")) != nullptr);
            expect(cache.save(makeHash("file3"), peaks).wasOk());

            expectEquals(dir.getNumEntries(), 3);
            expect(cache.getFileFor(makeHash("file0")).existsAsFile());
            expect(!cache.getFileFor(makeHash("file1")).existsAsFile());
            expect(cache.getFileFor(makeHash("file2")).existsAsFile());
            expect(cache.getFileFor(makeHash("file3")).existsAsFile());
        }

        beginTest("The default folder sits next to the settings file");
        {
            expectEquals(PeakCache::getDefaultFolder().getFileName(), juce::String("GEdit Studio Peaks"));
            expectEquals(PeakCache().getMaxBytes(), PeakCache::defaultMaxBytes);
        }
    }
};

static PeakCacheTests peakCacheTests;

} // namespace gedit::io
