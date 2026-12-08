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

#include "Engine/Mastering/WaveformPeaks.h"

#include <cmath>
#include <limits>

namespace gedit::engine
{

namespace
{
std::uint16_t encodeRms(double rms) noexcept
{
    const auto steps = std::round(rms * static_cast<double>(WaveformPeaks::rmsSteps));
    return static_cast<std::uint16_t>(juce::jlimit(0.0, 65535.0, steps));
}

std::uint8_t encodeReduction(float db) noexcept
{
    const auto steps = std::round(db * WaveformPeaks::reductionSteps);
    return static_cast<std::uint8_t>(juce::jlimit(0.0f, 255.0f, steps));
}
} // namespace

// --- WaveformPeaks ----------------------------------------------------------------------------
juce::int64 WaveformPeaks::getBucketSize(int level) noexcept
{
    juce::int64 size = samplesPerBucket;
    for (int i = 0; i < level; ++i)
        size *= levelFactor;
    return size;
}

juce::int64 WaveformPeaks::getNumBuckets(int level) const noexcept
{
    if (!juce::isPositiveAndBelow(level, getNumLevels()))
        return 0;
    return static_cast<juce::int64>(levels[static_cast<size_t>(level)].mins.size());
}

WaveformPeaks::Bucket WaveformPeaks::getBucket(int level, juce::int64 index) const noexcept
{
    if (!juce::isPositiveAndBelow(index, getNumBuckets(level)))
        return {};
    const auto& l = levels[static_cast<size_t>(level)];
    const auto i = static_cast<size_t>(index);
    Bucket b;
    b.min = l.mins[i];
    b.max = l.maxs[i];
    b.rms = static_cast<float>(l.rms[i]) / rmsSteps;
    b.reductionDb = static_cast<float>(l.reduction[i]) / reductionSteps;
    return b;
}

juce::int64 WaveformPeaks::samplesIn(int level, juce::int64 index) const noexcept
{
    const auto size = getBucketSize(level);
    return juce::jlimit<juce::int64>(0, size, length - index * size);
}

int WaveformPeaks::chooseLevel(double samplesPerPixel) const noexcept
{
    int level = 0;
    while (level + 1 < getNumLevels() && static_cast<double>(getBucketSize(level + 1)) <= samplesPerPixel)
        ++level;
    return level;
}

WaveformPeaks::Bucket WaveformPeaks::summarise(juce::int64 startSample, juce::int64 endSample) const noexcept
{
    if (isEmpty())
        return {};
    const auto start = juce::jlimit<juce::int64>(0, length - 1, startSample);
    const auto end = juce::jlimit<juce::int64>(start + 1, length, endSample);

    const auto level = chooseLevel(static_cast<double>(end - start));
    const auto size = getBucketSize(level);
    const auto first = start / size;
    const auto last = juce::jmin((end - 1) / size, getNumBuckets(level) - 1);
    if (last < first)
        return {};

    Bucket result;
    result.min = std::numeric_limits<float>::max();
    result.max = std::numeric_limits<float>::lowest();
    double weightedSquares = 0.0;
    double weight = 0.0;
    for (auto i = first; i <= last; ++i)
    {
        const auto b = getBucket(level, i);
        result.min = juce::jmin(result.min, b.min);
        result.max = juce::jmax(result.max, b.max);
        result.reductionDb = juce::jmax(result.reductionDb, b.reductionDb);
        const auto w = static_cast<double>(samplesIn(level, i));
        weightedSquares += static_cast<double>(b.rms) * static_cast<double>(b.rms) * w;
        weight += w;
    }
    result.rms = weight > 0.0 ? static_cast<float>(std::sqrt(weightedSquares / weight)) : 0.0f;
    return result;
}

float WaveformPeaks::getPeak() const noexcept
{
    if (isEmpty())
        return 0.0f;
    const auto top = getNumLevels() - 1;
    float peak = 0.0f;
    for (juce::int64 i = 0; i < getNumBuckets(top); ++i)
        peak = juce::jmax(peak, getBucket(top, i).getPeak());
    return peak;
}

double WaveformPeaks::getShareWithReductionOver(float db) const noexcept
{
    if (isEmpty())
        return 0.0;
    juce::int64 over = 0;
    const auto& level0 = levels.front();
    for (size_t i = 0; i < level0.reduction.size(); ++i)
        if (static_cast<float>(level0.reduction[i]) / reductionSteps > db)
            over += samplesIn(0, static_cast<juce::int64>(i));
    return static_cast<double>(over) / static_cast<double>(length);
}

size_t WaveformPeaks::getMemoryBytes() const noexcept
{
    size_t bytes = 0;
    for (const auto& l : levels)
        bytes += l.mins.size() * sizeof(float) + l.maxs.size() * sizeof(float) + l.rms.size() * sizeof(std::uint16_t) +
                 l.reduction.size() * sizeof(std::uint8_t);
    return bytes;
}

float WaveformPeaks::getCrestDb(const Bucket& bucket) noexcept
{
    const auto peak = bucket.getPeak();
    if (bucket.rms <= 0.0f || peak <= 0.0f)
        return 0.0f;
    return 20.0f * std::log10(peak / bucket.rms);
}

// --- WaveformPeaksBuilder ---------------------------------------------------------------------
void WaveformPeaksBuilder::Accumulator::merge(const Accumulator& other) noexcept
{
    if (other.isEmpty())
        return;
    if (isEmpty())
    {
        min = other.min;
        max = other.max;
    }
    else
    {
        min = juce::jmin(min, other.min);
        max = juce::jmax(max, other.max);
    }
    reduction = juce::jmax(reduction, other.reduction);
    sumSquares += other.sumSquares;
    frames += other.frames;
    ++children;
}

void WaveformPeaksBuilder::prepare(double sampleRate, juce::int64 expectedSamples)
{
    peaks = {};
    peaks.sampleRate = sampleRate;
    pending.assign(1, Accumulator{});
    peaks.levels.resize(1);

    // Reserve every level up front so a long render doesn't keep reallocating.
    auto buckets = (juce::jmax<juce::int64>(0, expectedSamples) + WaveformPeaks::samplesPerBucket - 1) /
                   WaveformPeaks::samplesPerBucket;
    for (size_t level = 0; buckets > 0; ++level)
    {
        if (level >= peaks.levels.size())
            peaks.levels.resize(level + 1);
        auto& l = peaks.levels[level];
        const auto n = static_cast<size_t>(buckets);
        l.mins.reserve(n);
        l.maxs.reserve(n);
        l.rms.reserve(n);
        l.reduction.reserve(n);
        if (buckets == 1)
            break;
        buckets = (buckets + WaveformPeaks::levelFactor - 1) / WaveformPeaks::levelFactor;
    }
    pending.resize(peaks.levels.size());
}

void WaveformPeaksBuilder::process(const float* left, const float* right, int numSamples, float reductionDb)
{
    if (left == nullptr || numSamples <= 0)
        return;
    if (right == nullptr)
        right = left;
    if (pending.empty())
        pending.resize(1);
    if (peaks.levels.empty())
        peaks.levels.resize(1);

    const auto reduction = -juce::jmin(0.0f, reductionDb);
    for (int i = 0; i < numSamples; ++i)
    {
        auto& acc = pending.front();
        const auto l = left[i];
        const auto r = right[i];
        const auto lo = juce::jmin(l, r);
        const auto hi = juce::jmax(l, r);
        if (acc.isEmpty())
        {
            acc.min = lo;
            acc.max = hi;
            acc.reduction = reduction;
        }
        else
        {
            acc.min = juce::jmin(acc.min, lo);
            acc.max = juce::jmax(acc.max, hi);
            acc.reduction = juce::jmax(acc.reduction, reduction);
        }
        acc.sumSquares +=
            static_cast<double>(l) * static_cast<double>(l) + static_cast<double>(r) * static_cast<double>(r);
        ++acc.frames;
        ++peaks.length;
        if (acc.frames == WaveformPeaks::samplesPerBucket)
            emit(0, true);
    }
}

void WaveformPeaksBuilder::store(WaveformPeaks::Level& level, const Accumulator& acc)
{
    level.mins.push_back(acc.min);
    level.maxs.push_back(acc.max);
    level.rms.push_back(encodeRms(std::sqrt(acc.sumSquares / (2.0 * static_cast<double>(acc.frames)))));
    level.reduction.push_back(encodeReduction(acc.reduction));
}

WaveformPeaks::Level WaveformPeaksBuilder::copyLevel(const WaveformPeaks::Level& from, size_t extra)
{
    WaveformPeaks::Level to;
    const auto size = from.mins.size() + extra;
    to.mins.reserve(size);
    to.maxs.reserve(size);
    to.rms.reserve(size);
    to.reduction.reserve(size);
    to.mins.assign(from.mins.begin(), from.mins.end());
    to.maxs.assign(from.maxs.begin(), from.maxs.end());
    to.rms.assign(from.rms.begin(), from.rms.end());
    to.reduction.assign(from.reduction.begin(), from.reduction.end());
    return to;
}

WaveformPeaks WaveformPeaksBuilder::snapshot() const
{
    WaveformPeaks result;
    result.sampleRate = peaks.sampleRate;
    if (peaks.levels.empty() || peaks.levels.front().mins.empty())
        return result;

    // Level 0: its finished buckets only, so the snapshot ends on a bucket boundary.
    const auto& finest = peaks.levels.front();
    result.length = static_cast<juce::int64>(finest.mins.size()) * WaveformPeaks::samplesPerBucket;
    const auto numLevels = juce::jmax(peaks.levels.size(), pending.size());
    result.levels.reserve(numLevels);
    result.levels.push_back(copyLevel(finest, 0));
    if (finest.mins.size() == 1)
        return result;

    // Above it: the finished buckets, then a provisional one with what is pending at this level plus
    // the provisional bucket of the level below (which, at level 1, is nothing: level 0's unfinished
    // bucket is left out). So each level covers exactly level 0's finished buckets.
    Accumulator carry;
    for (size_t level = 1; level < numLevels; ++level)
    {
        auto provisional = level < pending.size() ? pending[level] : Accumulator{};
        provisional.merge(carry);
        auto copy = level < peaks.levels.size() ? copyLevel(peaks.levels[level], 1) : WaveformPeaks::Level{};
        if (!provisional.isEmpty())
            store(copy, provisional);
        if (copy.mins.empty())
            break;
        const auto buckets = copy.mins.size();
        result.levels.push_back(std::move(copy));
        carry = provisional;
        if (buckets == 1)
            break; // this level covers everything: any above would repeat it
    }
    return result;
}

void WaveformPeaksBuilder::emit(size_t level, bool mergeUp)
{
    if (level >= peaks.levels.size())
        peaks.levels.resize(level + 1);
    if (level >= pending.size())
        pending.resize(level + 1);

    const auto acc = pending[level];
    pending[level] = {};
    if (acc.isEmpty())
        return;

    store(peaks.levels[level], acc);

    if (!mergeUp)
        return;
    if (level + 1 >= pending.size())
        pending.resize(level + 2);
    auto& parent = pending[level + 1];
    parent.merge(acc);
    if (parent.children == WaveformPeaks::levelFactor)
        emit(level + 1, true);
}

WaveformPeaks WaveformPeaksBuilder::finish()
{
    // Flush the partly filled buckets from the finest level up. A level goes on into the next only
    // while it has more than one bucket, so the top level ends with a single bucket.
    for (size_t level = 0; level < pending.size(); ++level)
    {
        if (pending[level].isEmpty())
            continue;
        const auto stored = level < peaks.levels.size() ? peaks.levels[level].mins.size() : 0;
        const bool hasHigher = level + 1 < pending.size() && !pending[level + 1].isEmpty();
        emit(level, stored + 1 > 1 || hasHigher);
    }

    // Drop levels that never got a bucket (reserved for a longer signal than arrived).
    while (!peaks.levels.empty() && peaks.levels.back().mins.empty())
        peaks.levels.pop_back();
    for (auto& l : peaks.levels)
    {
        l.mins.shrink_to_fit();
        l.maxs.shrink_to_fit();
        l.rms.shrink_to_fit();
        l.reduction.shrink_to_fit();
    }

    auto result = std::move(peaks);
    peaks = {};
    pending.clear();
    return result;
}

} // namespace gedit::engine
