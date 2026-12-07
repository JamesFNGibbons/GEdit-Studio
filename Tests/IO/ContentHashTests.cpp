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

#include "Detail/TestHelpers.h"

#include <juce_cryptography/juce_cryptography.h>

#include <cstring>

namespace gedit::io
{

class ContentHashTests : public juce::UnitTest
{
public:
    ContentHashTests() : juce::UnitTest("ContentHash", "GEdit") {}

    static juce::MemoryBlock makeData(size_t size, juce::uint32 seed)
    {
        juce::MemoryBlock block(size);
        auto* bytes = static_cast<juce::uint8*>(block.getData());
        for (size_t i = 0; i < size; ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            bytes[i] = static_cast<juce::uint8>(seed >> 24);
        }
        return block;
    }

    void runTest() override
    {
        beginTest("A small file hashes as SHA-256 of itself twice plus its size, matching ofData");
        {
            TestDirectory dir;
            const auto data = makeData(5000, 1);
            const auto file = dir.getChild("a.bin");
            expect(file.replaceWithData(data.getData(), data.getSize()));

            juce::MemoryBlock message;
            message.append(data.getData(), data.getSize());
            message.append(data.getData(), data.getSize());
            const juce::uint64 size = 5000;
            message.append(&size, sizeof(size)); // the tests run on little-endian machines
            const auto expected = juce::SHA256(message).getRawData();

            const auto hash = ContentHash::ofFile(file);
            expect(hash.has_value());
            expect(std::memcmp(hash->getDigest().data(), expected.getData(), ContentHash::digestSize) == 0);
            expectEquals(hash->getFileSize(), juce::int64(5000));
            expect(*hash == ContentHash::ofData(data.getData(), data.getSize()));
        }

        beginTest("Stable: the same contents hash the same, whatever the file is called or where it is");
        {
            TestDirectory dir;
            const auto data = makeData(3 * 1024 * 1024 + 17, 2);
            const auto a = dir.getChild("a.wav"), b = dir.getChild("sub/renamed.wav");
            expect(a.replaceWithData(data.getData(), data.getSize()));
            expect(b.getParentDirectory().createDirectory().wasOk());
            expect(b.replaceWithData(data.getData(), data.getSize()));
            const auto ha = ContentHash::ofFile(a), hb = ContentHash::ofFile(b), again = ContentHash::ofFile(a);
            expect(ha && hb && again);
            expect(*ha == *hb);
            expect(*ha == *again);
            expect(*ha == ContentHash::ofData(data.getData(), data.getSize()));
        }

        beginTest("Changes to the start, the end or the size change the hash");
        {
            const auto data = makeData(3 * 1024 * 1024, 3);
            const auto original = ContentHash::ofData(data.getData(), data.getSize());

            auto first = data;
            static_cast<juce::uint8*>(first.getData())[0] ^= 1;
            expect(!(ContentHash::ofData(first.getData(), first.getSize()) == original));

            auto last = data;
            static_cast<juce::uint8*>(last.getData())[last.getSize() - 1] ^= 1;
            expect(!(ContentHash::ofData(last.getData(), last.getSize()) == original));

            auto longer = data;
            longer.append("x", 1);
            expect(!(ContentHash::ofData(longer.getData(), longer.getSize()) == original));

            // Documented limit: the middle of a large file isn't read.
            auto middle = data;
            static_cast<juce::uint8*>(middle.getData())[data.getSize() / 2] ^= 1;
            expect(ContentHash::ofData(middle.getData(), middle.getSize()) == original);
        }

        beginTest("Files with the same ends but different sizes differ");
        {
            // Both files are just their 1 MB ends of zeros; only the size tells them apart.
            juce::MemoryBlock small(2 * 1024 * 1024, true), large(3 * 1024 * 1024, true);
            expect(!(ContentHash::ofData(small.getData(), small.getSize()) ==
                     ContentHash::ofData(large.getData(), large.getSize())));
        }

        beginTest("Missing files have no hash; empty files do");
        {
            TestDirectory dir;
            expect(!ContentHash::ofFile(dir.getChild("missing.wav")).has_value());
            const auto empty = dir.getChild("empty.wav");
            expect(empty.create().wasOk());
            const auto hash = ContentHash::ofFile(empty);
            expect(hash.has_value());
            expectEquals(hash->getFileSize(), juce::int64(0));
        }

        beginTest("toString and fromString round-trip; garbage is rejected");
        {
            const auto data = makeData(1000, 4);
            const auto hash = ContentHash::ofData(data.getData(), data.getSize());
            const auto text = hash.toString();
            expectEquals(text.length(), 64 + 1 + 4);
            expect(text.endsWith("-1000"));
            const auto parsed = ContentHash::fromString(text);
            expect(parsed.has_value() && *parsed == hash);

            expect(!ContentHash::fromString({}).has_value());
            expect(!ContentHash::fromString("abc-12").has_value());
            expect(!ContentHash::fromString(text.replace("-", "+")).has_value());
            expect(!ContentHash::fromString(text.toUpperCase()).has_value());
            expect(!ContentHash::fromString(text + "x").has_value());
        }
    }
};

static ContentHashTests contentHashTests;

} // namespace gedit::io
