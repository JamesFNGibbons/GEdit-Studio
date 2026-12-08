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

#include "DSP/Restoration/Declipper.h"

#include "DSP/Restoration/ArModel.h"
#include "DSP/Restoration/RestorationMath.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gedit::dsp
{

using restoration::toSize;

namespace
{

/** Extremes quieter than this are never treated as clipping. */
constexpr float minimumClipLevel = 0.05f;
constexpr double noThreshold = 1.0e30;

double clampStrength(float strength) { return static_cast<double>(juce::jlimit(0.0f, 1.0f, strength)); }

} // namespace

//==============================================================================
ClipLevelScanner::ClipLevelScanner(int numChannelsToUse)
{
    levels.maximum.assign(toSize(std::max(1, numChannelsToUse)), 0.0f);
    levels.minimum.assign(toSize(std::max(1, numChannelsToUse)), 0.0f);
}

void ClipLevelScanner::addBlock(const float* const* channels, int numSamples)
{
    for (size_t ch = 0; ch < levels.maximum.size(); ++ch)
    {
        const auto* x = channels[ch];
        auto high = levels.maximum[ch];
        auto low = levels.minimum[ch];
        for (int i = 0; i < numSamples; ++i)
        {
            high = std::max(high, x[i]);
            low = std::min(low, x[i]);
        }
        levels.maximum[ch] = high;
        levels.minimum[ch] = low;
    }
}

//==============================================================================
Declipper::Declipper(float strength, const ClipLevels& levels, double sampleRate, int numChannelsToUse)
    : RestorationStage(numChannelsToUse, restoration::samplesFor(0.25, sampleRate),
                       restoration::samplesFor(0.05, sampleRate), restoration::samplesFor(0.25, sampleRate), true),
      minRun(clampStrength(strength) > 0.75 ? 2 : 3),
      maxRun(restoration::samplesFor(0.02, sampleRate, 8)),
      order(std::min(48, restoration::scaledFor(24, sampleRate, 12))),
      context(restoration::scaledFor(1024, sampleRate, 256)),
      groupSpan(restoration::scaledFor(2048, sampleRate, 512))
{
    const auto s = clampStrength(strength);
    const auto tolerance = 2.0e-4 + 0.02 * s * s;
    const int channels = getNumChannels();
    positiveThreshold.assign(toSize(channels), noThreshold);
    negativeThreshold.assign(toSize(channels), -noThreshold);
    for (int ch = 0; ch < channels; ++ch)
    {
        const auto index = toSize(ch);
        if (index < levels.maximum.size() && levels.maximum[index] >= minimumClipLevel)
            positiveThreshold[index] = static_cast<double>(levels.maximum[index]) * (1.0 - tolerance);
        if (index < levels.minimum.size() && levels.minimum[index] <= -minimumClipLevel)
            negativeThreshold[index] = static_cast<double>(levels.minimum[index]) * (1.0 - tolerance);
    }
    repairedMasks.assign(toSize(channels), std::vector<unsigned char>(toSize(getWorkSize()), 0));
}

Declipper::~Declipper() = default;

bool Declipper::mayBeClipped(const ClipLevels& levels) noexcept
{
    for (auto v : levels.maximum)
        if (v >= minimumClipLevel)
            return true;
    for (auto v : levels.minimum)
        if (v <= -minimumClipLevel)
            return true;
    return false;
}

int Declipper::classify(const float* x, const unsigned char* repaired, int index, int channel) const noexcept
{
    if (repaired[index] != 0)
        return 0;
    const auto value = static_cast<double>(x[index]);
    if (value >= positiveThreshold[toSize(channel)])
        return 1;
    if (value <= negativeThreshold[toSize(channel)])
        return -1;
    return 0;
}

void Declipper::processBlock(float* const* work, float* const* out)
{
    const int history = getHistorySize();
    const int block = getBlockSize();
    const int length = getWorkSize();

    for (int ch = 0; ch < getNumChannels(); ++ch)
    {
        float* x = work[ch];
        auto* repaired = repairedMasks[toSize(ch)].data();
        if (blocksSeen > 0)
        {
            // Keep the mask aligned with the work buffer, which slid by one block.
            std::memmove(repaired, repaired + block, toSize(history + getLookaheadSize()));
            std::fill(repaired + history + getLookaheadSize(), repaired + length, static_cast<unsigned char>(0));
        }

        // Runs starting in this block (a run continuing from the history was the last block's).
        runs.clear();
        int i = history;
        {
            const auto previous = classify(x, repaired, history - 1, ch);
            if (previous != 0)
                while (i < length && classify(x, repaired, i, ch) == previous)
                    ++i;
        }
        while (i < history + block)
        {
            const auto sign = classify(x, repaired, i, ch);
            if (sign == 0)
            {
                ++i;
                continue;
            }
            const int start = i;
            while (i < length && classify(x, repaired, i, ch) == sign)
                ++i;
            const int runLength = i - start;
            if (runLength >= minRun && runLength <= maxRun && i + order + 1 <= length)
                runs.push_back({start, i, sign});
        }

        // Runs close together share one model and one joint solve.
        size_t first = 0;
        while (first < runs.size())
        {
            size_t last = first + 1;
            while (last < runs.size())
            {
                const auto& next = runs[last];
                const bool isNear =
                    next.start < runs[first].start + groupSpan || next.start < runs[last - 1].end + 2 * order;
                if (!isNear || next.end - runs[first].start > 2 * groupSpan)
                    break;
                ++last;
            }
            repairGroup(x, repaired, length, ch, runs.data() + first, static_cast<int>(last - first));
            first = last;
        }

        juce::FloatVectorOperations::copy(out[ch], x + history, block);
    }
    ++blocksSeen;
}

void Declipper::repairGroup(float* x, unsigned char* repaired, int length, int channel, const Run* group, int numRuns)
{
    const int groupStart = group[0].start;
    const int groupEnd = group[numRuns - 1].end;

    // Fit window: the runs plus `context` either side, with every clipped sample excluded.
    const int fitStart = std::max(0, groupStart - context);
    const int fitEnd = std::min(length, groupEnd + context);
    const int fitLength = fitEnd - fitStart;
    std::vector<double> fitData(toSize(fitLength));
    std::vector<unsigned char> exclude(toSize(fitLength), 0);
    auto* fd = fitData.data();
    auto* ex = exclude.data();
    for (int i = 0; i < fitLength; ++i)
    {
        fd[i] = static_cast<double>(x[fitStart + i]);
        ex[i] = static_cast<unsigned char>(classify(x, repaired, fitStart + i, channel) != 0 ? 1 : 0);
    }

    int p = order;
    std::vector<double> a(toSize(p), 0.0);
    while (p >= 4 && !ArModel::fitCovariance(fd, fitLength, ex, p, a.data()))
        p /= 2;
    if (p < 4 || groupStart - p < 0 || groupEnd + p > length)
        return;

    // LSAR window: the runs plus p samples either side.
    const int windowStart = groupStart - p;
    const int windowLength = groupEnd + p - windowStart;
    std::vector<double> values(toSize(windowLength));
    std::vector<unsigned char> unknown(toSize(windowLength), 0);
    std::vector<signed char> boundSign(toSize(windowLength), 0);
    std::vector<double> bound(toSize(windowLength), 0.0);
    auto* v = values.data();
    auto* u = unknown.data();
    auto* bs = boundSign.data();
    auto* bd = bound.data();
    for (int i = 0; i < windowLength; ++i)
        v[i] = static_cast<double>(x[windowStart + i]);
    for (int r = 0; r < numRuns; ++r)
        for (int i = group[r].start; i < group[r].end; ++i)
        {
            const int local = i - windowStart;
            u[local] = 1;
            bs[local] = static_cast<signed char>(group[r].sign);
            bd[local] = v[local]; // the reconstruction must go beyond what was recorded
        }

    if (!ArModel::interpolate(v, windowLength, u, a.data(), p, bs, bd))
        return;

    for (int r = 0; r < numRuns; ++r)
    {
        for (int i = group[r].start; i < group[r].end; ++i)
        {
            const auto value = v[i - windowStart];
            if (std::isfinite(value))
                x[i] = static_cast<float>(value);
            repaired[i] = 1;
        }
        samplesRepaired += group[r].end - group[r].start;
    }
    runsRepaired += numRuns;
}

} // namespace gedit::dsp
