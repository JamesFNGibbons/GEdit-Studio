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

#include "IO/Peaks/PeakData.h"

#include "IO/Peaks/PeakBuilder.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace gedit::io
{

class PeakDataTests : public juce::UnitTest
{
public:
    PeakDataTests() : juce::UnitTest("PeakData", "GEdit") {}

    /** Noise under a slow envelope, with a few loud spikes, so every peak differs. */
    static juce::AudioBuffer<float> makeSignal(int channels, int length)
    {
        juce::AudioBuffer<float> buffer(channels, length);
        juce::Random random(42);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < length; ++i)
            {
                const auto envelope = 0.5f + 0.5f * std::sin(static_cast<float>(i) * 0.0003f + static_cast<float>(ch));
                buffer.setSample(ch, i, (random.nextFloat() * 2.0f - 1.0f) * envelope);
            }
        buffer.setSample(0, length / 3, 1.5f); // beyond full scale: stored clamped
        buffer.setSample(channels - 1, length / 2, -0.999f);
        return buffer;
    }

    /** Feeds `buffer` in irregular blocks. */
    static PeakData build(const juce::AudioBuffer<float>& buffer, double rate = 44100.0)
    {
        PeakBuilder builder(rate, buffer.getNumChannels(), buffer.getNumSamples());
        const int blocks[] = {1000, 77, 1, 4096, 129, 33333};
        int position = 0, which = 0;
        while (position < buffer.getNumSamples())
        {
            const auto n = juce::jmin(blocks[which++ % 6], buffer.getNumSamples() - position);
            const float* pointers[2] = {buffer.getReadPointer(0) + position,
                                        buffer.getReadPointer(buffer.getNumChannels() - 1) + position};
            builder.process(pointers, n);
            position += n;
        }
        builder.finish();
        return builder.take();
    }

    void expectMatchesBruteForce(const PeakData& peaks, const juce::AudioBuffer<float>& buffer)
    {
        const auto length = static_cast<juce::int64>(buffer.getNumSamples());
        for (int level = 0; level < PeakData::numLevels; ++level)
        {
            const auto spp = static_cast<juce::int64>(PeakData::levelSamplesPerPeak[static_cast<size_t>(level)]);
            expectEquals(peaks.getNumPeaks(level), (length + spp - 1) / spp,
                         "peak count at level " + juce::String(level));
            expectEquals(peaks.getNumPeaks(level), peaks.getExpectedPeaks(level));

            int mismatches = 0;
            for (juce::int64 p = 0; p < peaks.getNumPeaks(level); ++p)
                for (int ch = 0; ch < peaks.getNumChannels(); ++ch)
                {
                    const auto start = p * spp, end = juce::jmin(length, start + spp);
                    auto lo = buffer.getSample(ch, static_cast<int>(start)), hi = lo;
                    for (auto i = start; i < end; ++i)
                    {
                        lo = juce::jmin(lo, buffer.getSample(ch, static_cast<int>(i)));
                        hi = juce::jmax(hi, buffer.getSample(ch, static_cast<int>(i)));
                    }
                    if (peaks.getMin(level, p, ch) != PeakData::toStored(lo) ||
                        peaks.getMax(level, p, ch) != PeakData::toStored(hi))
                        ++mismatches;
                }
            expectEquals(mismatches, 0, "level " + juce::String(level));
        }
    }

    void runTest() override
    {
        beginTest("Every level of a stereo file matches the brute-force min/max of its samples");
        {
            const auto buffer = makeSignal(2, 200003); // not a multiple of any level
            const auto peaks = build(buffer);
            expect(peaks.isComplete());
            expectEquals(peaks.getNumChannels(), 2);
            expectEquals(peaks.getLengthSamples(), juce::int64(200003));
            expectMatchesBruteForce(peaks, buffer);
            expectEquals(peaks.getMax(0, (200003 / 3) / 128, 0), std::int16_t(32767)); // clamped spike
        }

        beginTest("Mono and very short files");
        {
            const auto mono = makeSignal(1, 50000);
            const auto peaks = build(mono);
            expectEquals(peaks.getNumChannels(), 1);
            expectMatchesBruteForce(peaks, mono);

            const auto tiny = makeSignal(2, 5);
            const auto tinyPeaks = build(tiny);
            for (int level = 0; level < PeakData::numLevels; ++level)
                expectEquals(tinyPeaks.getNumPeaks(level), juce::int64(1));
            expectMatchesBruteForce(tinyPeaks, tiny);
        }

        beginTest("chooseLevel picks the coarsest level with at most one peak per column");
        {
            expectEquals(PeakData::chooseLevel(1.0), 0);
            expectEquals(PeakData::chooseLevel(511.0), 0);
            expectEquals(PeakData::chooseLevel(512.0), 1);
            expectEquals(PeakData::chooseLevel(10000.0), 3);
            expectEquals(PeakData::chooseLevel(1.0e9), PeakData::numLevels - 1);
        }

        beginTest("getColumns covers each column's samples, at any zoom");
        {
            const double rate = 1000.0;
            const auto buffer = makeSignal(2, 400000);
            const auto peaks = build(buffer, rate);

            // Whole file in one column: the global min/max.
            PeakData::Column one;
            peaks.getColumns(0, 0.0, 400.0, &one, 1);
            const auto range = buffer.findMinMax(0, 0, buffer.getNumSamples());
            expect(one.valid);
            expectEquals(one.min, PeakData::fromStored(PeakData::toStored(range.getStart())));
            expectEquals(one.max, PeakData::fromStored(PeakData::toStored(range.getEnd())));

            // Columns aligned with peaks at each level's own zoom equal that level's peaks; at a
            // zoom between levels each column still contains its samples' min/max.
            for (const double samplesPerColumn : {128.0, 512.0, 700.0, 2048.0, 5000.0, 32768.0, 100000.0})
            {
                constexpr int numColumns = 50;
                PeakData::Column cols[numColumns];
                const auto level = peaks.getColumns(1, 0.0, samplesPerColumn / rate, cols, numColumns);
                expectEquals(level, PeakData::chooseLevel(samplesPerColumn));
                int wrong = 0;
                for (int i = 0; i < numColumns; ++i)
                {
                    const auto a = static_cast<int>(std::floor(samplesPerColumn * i));
                    const auto b =
                        juce::jmin(buffer.getNumSamples(), static_cast<int>(std::floor(samplesPerColumn * (i + 1))));
                    if (a >= buffer.getNumSamples())
                    {
                        wrong += cols[i].valid ? 1 : 0;
                        continue;
                    }
                    const auto r = buffer.findMinMax(1, a, b - a);
                    if (!cols[i].valid || cols[i].min > PeakData::fromStored(PeakData::toStored(r.getStart())) ||
                        cols[i].max < PeakData::fromStored(PeakData::toStored(r.getEnd())))
                        ++wrong;
                }
                expectEquals(wrong, 0, "samples per column " + juce::String(samplesPerColumn));
            }

            // Outside the file: invalid.
            PeakData::Column cols[4];
            peaks.getColumns(0, -10.0, 1.0, cols, 4);
            expect(!cols[0].valid);
            peaks.getColumns(0, 500.0, 1.0, cols, 4);
            expect(!cols[0].valid && !cols[3].valid);
        }

        beginTest("A partial build draws only what is ready");
        {
            const auto buffer = makeSignal(2, 100000);
            PeakBuilder builder(1000.0, 2, 100000);
            const float* pointers[2] = {buffer.getReadPointer(0), buffer.getReadPointer(1)};
            builder.process(pointers, 40000);
            const auto partial = builder.snapshot();
            expect(!partial->isComplete());
            expectEquals(partial->getReadySamples(), juce::int64(40000));

            PeakData::Column cols[10]; // 10 s each
            partial->getColumns(0, 0.0, 10.0, cols, 10);
            expect(cols[0].valid && cols[3].valid);
            expect(!cols[4].valid && !cols[9].valid);
        }
    }
};

static PeakDataTests peakDataTests;

} // namespace gedit::io
