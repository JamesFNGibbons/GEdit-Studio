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

#include "Core/Concurrency/SampleRing.h"

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <thread>
#include <vector>

namespace gedit::core
{

class SampleRingTests : public juce::UnitTest
{
public:
    SampleRingTests() : juce::UnitTest("SampleRing", "GEdit") {}

    void runTest() override
    {
        beginTest("The capacity is a power of two");
        {
            expectEquals(SampleRing::roundUpToPowerOfTwo(0), 2);
            expectEquals(SampleRing::roundUpToPowerOfTwo(4096), 4096);
            expectEquals(SampleRing::roundUpToPowerOfTwo(4097), 8192);
            SampleRing ring(1000);
            expectEquals(ring.getCapacity(), 1024);
        }

        beginTest("The newest samples come back oldest first");
        {
            SampleRing ring(8);
            std::array<float, 12> input{};
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = static_cast<float>(i);
            std::array<float, 8> output{};

            expect(!ring.readLatest(output.data(), 4)); // nothing pushed yet
            ring.push(input.data(), 3);
            expect(!ring.readLatest(output.data(), 4)); // not enough yet
            ring.push(input.data() + 3, 9);             // wraps around
            expect(ring.getWriteCount() == 12u);
            expect(ring.readLatest(output.data(), 4));
            for (size_t i = 0; i < 4; ++i)
                expectEquals(output[i], static_cast<float>(8 + i));
            expect(ring.readLatest(output.data(), 8));
            expectEquals(output[0], 4.0f);
            expect(!ring.readLatest(output.data(), 9)); // more than the ring holds

            ring.clear();
            expect(ring.getWriteCount() == 0u);
            expect(!ring.readLatest(output.data(), 1));
        }

        beginTest("Two channels are mixed to mono");
        {
            SampleRing ring(4);
            const std::array<float, 2> left{1.0f, 0.5f}, right{0.0f, -0.5f};
            ring.pushMixed(left.data(), right.data(), 2);
            std::array<float, 2> output{};
            expect(ring.readLatest(output.data(), 2));
            expectEquals(output[0], 0.5f);
            expectEquals(output[1], 0.0f);
        }

        beginTest("A reader never sees a torn copy while a writer laps it");
        {
            // The writer pushes a ramp (sample n has the value n); a good read is a run of consecutive
            // values. The ring is small next to the read, so the writer laps the reader often.
            SampleRing ring(1024);
            constexpr int readSize = 900;
            constexpr int blockSize = 37;
            constexpr int totalSamples = 4'000'000; // stays exact in a float (< 2^24)
            std::atomic<bool> done{false};

            std::thread writer(
                [&]
                {
                    std::array<float, blockSize> block{};
                    for (int n = 0; n < totalSamples; n += blockSize)
                    {
                        for (int i = 0; i < blockSize; ++i)
                            block[static_cast<size_t>(i)] = static_cast<float>(n + i);
                        ring.push(block.data(), blockSize);
                    }
                    done.store(true);
                });

            std::vector<float> output(readSize);
            int goodReads = 0, tornReads = 0, badReads = 0;
            while (!done.load() || goodReads == 0)
            {
                if (!ring.readLatest(output.data(), readSize))
                {
                    ++tornReads;
                    continue;
                }
                ++goodReads;
                for (size_t i = 1; i < output.size(); ++i)
                    if (!juce::exactlyEqual(output[i], output[i - 1] + 1.0f))
                    {
                        ++badReads;
                        break;
                    }
            }
            writer.join();
            expect(goodReads > 0);
            expectEquals(badReads, 0);
            logMessage("SampleRing: " + juce::String(goodReads) + " good reads, " + juce::String(tornReads) +
                       " retried");
        }
    }
};

static SampleRingTests sampleRingTests;

} // namespace gedit::core
