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

#include "IO/SampleSpool.h"

#include "Detail/TestHelpers.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>

namespace gedit::io
{

namespace
{
/** A sample that depends on its frame and channel, so any misplaced frame shows. */
float valueAt(juce::int64 frame, int channel)
{
    return static_cast<float>(frame % 10007) * 1.0e-4f - 0.5f + static_cast<float>(channel) * 0.25f;
}

/** `numFrames` frames of valueAt() from `firstFrame`, two channels. */
juce::AudioBuffer<float> makeFrames(juce::int64 firstFrame, int numFrames)
{
    juce::AudioBuffer<float> buffer(2, numFrames);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < numFrames; ++i)
            buffer.setSample(c, i, valueAt(firstFrame + i, c));
    return buffer;
}
} // namespace

class SampleSpoolTests : public juce::UnitTest
{
public:
    SampleSpoolTests() : juce::UnitTest("SampleSpool", "GEdit") {}

    void runTest() override
    {
        TestDirectory folder;

        beginTest("Reads back exactly what was written, in any blocks");
        {
            auto error = juce::Result::ok();
            auto spool = SampleSpool::create(folder.getChild("a.f32"), 2, error);
            expect(spool != nullptr, error.getErrorMessage());
            if (spool == nullptr)
                return;
            expectEquals(static_cast<int>(spool->getNumFrames()), 0);

            // Written from awkward offsets of larger buffers.
            juce::int64 written = 0;
            juce::Random random(3);
            while (written < 20000)
            {
                const auto count = 1 + random.nextInt(3000);
                const auto offset = random.nextInt(50);
                juce::AudioBuffer<float> block(2, offset + count);
                block.clear();
                const auto frames = makeFrames(written, count);
                for (int c = 0; c < 2; ++c)
                    block.copyFrom(c, offset, frames, c, 0, count);
                expect(spool->append(block, offset, count).wasOk());
                written += count;
                expectEquals(spool->getNumFrames(), written);
            }

            SampleSpool::Reader reader(spool);
            juce::AudioBuffer<float> dest(2, 4096);
            int mismatches = 0;
            for (juce::int64 start = 0; start < written; start += 4000)
            {
                const auto want = static_cast<int>(std::min<juce::int64>(4000, written - start));
                const auto got = reader.read(start, dest, 7, want);
                expectEquals(got, want);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < got; ++i)
                        if (!juce::exactlyEqual(dest.getSample(c, 7 + i), valueAt(start + i, c)))
                            ++mismatches;
            }
            expectEquals(mismatches, 0);
        }

        beginTest("Frames not written yet read as silence");
        {
            auto error = juce::Result::ok();
            auto spool = SampleSpool::create(folder.getChild("b.f32"), 2, error);
            expect(spool != nullptr);
            if (spool == nullptr)
                return;
            expect(spool->append(makeFrames(0, 100), 0, 100).wasOk());

            SampleSpool::Reader reader(spool);
            juce::AudioBuffer<float> dest(2, 200);
            for (int c = 0; c < 2; ++c)
                juce::FloatVectorOperations::fill(dest.getWritePointer(c), 9.0f, 200);

            expectEquals(reader.read(50, dest, 0, 200), 50);
            expectEquals(dest.getSample(0, 0), valueAt(50, 0));
            expectEquals(dest.getSample(1, 49), valueAt(99, 1));
            expectEquals(dest.getSample(0, 50), 0.0f);
            expectEquals(dest.getSample(1, 199), 0.0f);

            expectEquals(reader.read(100, dest, 0, 10), 0); // just past the end
            expectEquals(reader.read(-5, dest, 0, 10), 0);
            expectEquals(dest.getMagnitude(0, 10), 0.0f);
        }

        beginTest("A reader on another thread only ever sees whole, correct frames");
        {
            auto error = juce::Result::ok();
            auto spool = SampleSpool::create(folder.getChild("c.f32"), 2, error);
            expect(spool != nullptr);
            if (spool == nullptr)
                return;

            constexpr juce::int64 total = 400000;
            std::atomic<int> mismatches{0}, backwards{0}, reads{0};

            std::thread reader(
                [&]
                {
                    SampleSpool::Reader spoolReader(spool);
                    juce::AudioBuffer<float> dest(2, 2048);
                    juce::Random random(5);
                    juce::int64 last = 0;
                    while (last < total)
                    {
                        const auto available = spool->getNumFrames();
                        if (available < last)
                            ++backwards;
                        last = available;
                        if (available == 0)
                            continue;

                        // A block ending at the newest frame published, and one at random.
                        for (const auto start : {std::max<juce::int64>(0, available - 2048),
                                                 static_cast<juce::int64>(random.nextInt64() & 0x7fffffff) % available})
                        {
                            const auto want = static_cast<int>(std::min<juce::int64>(2048, available - start));
                            const auto got = spoolReader.read(start, dest, 0, want);
                            if (got != want)
                                ++mismatches;
                            for (int c = 0; c < 2; ++c)
                                for (int i = 0; i < got; ++i)
                                    if (!juce::exactlyEqual(dest.getSample(c, i), valueAt(start + i, c)))
                                        ++mismatches;
                            ++reads;
                        }
                    }
                });

            juce::int64 written = 0;
            juce::Random random(9);
            bool ok = true;
            while (written < total)
            {
                const auto count = static_cast<int>(std::min<juce::int64>(1 + random.nextInt(6000), total - written));
                ok = ok && spool->append(makeFrames(written, count), 0, count).wasOk();
                written += count;
            }
            reader.join();

            expect(ok);
            expectEquals(mismatches.load(), 0);
            expectEquals(backwards.load(), 0);
            expectGreaterThan(reads.load(), 0);
        }

        beginTest("The file goes with the spool and its last reader");
        {
            const auto file = folder.getChild("d.f32");
            auto error = juce::Result::ok();
            auto spool = SampleSpool::create(file, 2, error);
            expect(spool != nullptr && file.existsAsFile());
            if (spool == nullptr)
                return;
            expect(spool->append(makeFrames(0, 10), 0, 10).wasOk());

            auto reader = std::make_unique<SampleSpool::Reader>(spool);
            spool.reset();
            expect(file.existsAsFile()); // the reader still holds it
            juce::AudioBuffer<float> dest(2, 10);
            expectEquals(reader->read(0, dest, 0, 10), 10);
            reader.reset();
            expect(!file.exists());
        }
    }
};

static SampleSpoolTests sampleSpoolTests;

} // namespace gedit::io
