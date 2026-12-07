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
#include <vector>

namespace gedit::io
{

/** Waveform peaks of an audio file: the minimum and maximum sample of each channel over blocks of
    samples, at several resolutions (levels), so a waveform can be drawn at any zoom by reading about
    one peak per pixel.

    Level k holds one peak per levelSamplesPerPeak[k] samples; each level is 4x coarser than the one
    below and is exactly the min/max of the samples it covers. Values are stored as int16 (sample *
    32767, rounded, clamped to +-1). Mono files have one channel; anything wider keeps its first two.

    Built by io::PeakBuilder (possibly partly: getReadySamples() says how much of the file, from the
    start, is covered so far), saved and loaded by io::PeakCache. Once built it is shared read-only
    between threads as std::shared_ptr<const PeakData>; const methods may be called from any thread. */
class PeakData
{
public:
    static constexpr int numLevels = 5;
    /** Samples per peak of each level, finest first. */
    static constexpr std::array<int, numLevels> levelSamplesPerPeak{128, 512, 2048, 8192, 32768};
    /** How many peaks of one level make one peak of the next. */
    static constexpr int levelRatio = 4;
    static constexpr int maxChannels = 2;

    /** One level's peaks: for each peak, for each channel, min then max. */
    using Values = std::vector<std::int16_t>;

    /** The min and max (-1..1) of one channel over one pixel column. */
    struct Column
    {
        float min = 0.0f, max = 0.0f;
        bool valid = false; ///< false where the column is outside the file or not built yet
    };

    PeakData() = default;
    /** Empty levels for a file of this shape (numChannels is clamped to 1..maxChannels). Any thread. */
    PeakData(double sampleRate, int numChannels, juce::int64 lengthSamples);

    double getSampleRate() const noexcept { return sampleRate; }
    int getNumChannels() const noexcept { return numChannels; }
    juce::int64 getLengthSamples() const noexcept { return lengthSamples; }
    double getLengthSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double>(lengthSamples) / sampleRate : 0.0;
    }

    /** How many samples from the start the peaks cover; getLengthSamples() once complete. */
    juce::int64 getReadySamples() const noexcept { return readySamples; }
    bool isComplete() const noexcept { return readySamples >= lengthSamples; }
    /** True for a quick preview (PeakBuilder::readPreview): only the coarsest level, from samples
        spread across the file, so its peaks can be smaller than the true ones. Never cached. */
    bool isApproximate() const noexcept { return approximate; }
    void setApproximate(bool isApprox) noexcept { approximate = isApprox; }

    /** Builder and loader only. */
    void setReadySamples(juce::int64 samples) noexcept
    {
        readySamples = juce::jlimit<juce::int64>(0, lengthSamples, samples);
    }

    /** A level's values (see Values). The non-const one is for the builder and loader. */
    const Values& getLevel(int level) const noexcept { return levels[static_cast<size_t>(level)]; }
    Values& getLevel(int level) noexcept { return levels[static_cast<size_t>(level)]; }

    /** Peaks currently in a level. */
    juce::int64 getNumPeaks(int level) const noexcept
    {
        return static_cast<juce::int64>(getLevel(level).size()) / (2 * numChannels);
    }
    /** Peaks a complete level has: ceil(length / samples per peak). */
    juce::int64 getExpectedPeaks(int level) const noexcept;

    /** Min and max of peak `index` of `channel` at `level`, as stored. */
    std::int16_t getMin(int level, juce::int64 index, int channel) const noexcept
    {
        return getLevel(level)[static_cast<size_t>((index * numChannels + channel) * 2)];
    }
    std::int16_t getMax(int level, juce::int64 index, int channel) const noexcept
    {
        return getLevel(level)[static_cast<size_t>((index * numChannels + channel) * 2 + 1)];
    }

    /** The coarsest level with no more than `samplesPerColumn` samples per peak (level 0 if even that
        is too coarse). getColumns() moves to a coarser level if that one is empty (a preview). */
    static int chooseLevel(double samplesPerColumn) noexcept;

    /** Fills out[0..numColumns) with the min and max of `channel` over consecutive columns, column i
        covering [startSeconds + i * secondsPerColumn, startSeconds + (i + 1) * secondsPerColumn), read
        from the level chooseLevel() picks, so the cost is about one peak per column at any zoom.
        Columns outside the file or beyond what is built are marked invalid. Returns the level used.
        Allocates nothing. Any thread. */
    int getColumns(int channel, double startSeconds, double secondsPerColumn, Column* out,
                   int numColumns) const noexcept;

    /** int16 <-> float conversion used for the stored values. */
    static std::int16_t toStored(float sample) noexcept
    {
        return static_cast<std::int16_t>(juce::roundToInt(juce::jlimit(-1.0f, 1.0f, sample) * 32767.0f));
    }
    static float fromStored(std::int16_t value) noexcept { return static_cast<float>(value) / 32767.0f; }

private:
    double sampleRate = 0.0;
    int numChannels = 1;
    juce::int64 lengthSamples = 0;
    juce::int64 readySamples = 0;
    bool approximate = false;
    std::array<Values, numLevels> levels;

    JUCE_LEAK_DETECTOR(PeakData)
};

} // namespace gedit::io
