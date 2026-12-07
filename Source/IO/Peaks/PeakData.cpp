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

#include <cmath>

namespace gedit::io
{

PeakData::PeakData(double rate, int channels, juce::int64 length)
    : sampleRate(rate),
      numChannels(juce::jlimit(1, maxChannels, channels)),
      lengthSamples(juce::jmax<juce::int64>(0, length))
{
}

juce::int64 PeakData::getExpectedPeaks(int level) const noexcept
{
    const auto spp = static_cast<juce::int64>(levelSamplesPerPeak[static_cast<size_t>(level)]);
    return (lengthSamples + spp - 1) / spp;
}

int PeakData::chooseLevel(double samplesPerColumn) noexcept
{
    int level = 0;
    while (level + 1 < numLevels &&
           static_cast<double>(levelSamplesPerPeak[static_cast<size_t>(level + 1)]) <= samplesPerColumn)
        ++level;
    return level;
}

int PeakData::getColumns(int channel, double startSeconds, double secondsPerColumn, Column* out,
                         int numColumns) const noexcept
{
    const auto spc = secondsPerColumn * sampleRate;
    auto level = chooseLevel(spc);
    while (level + 1 < numLevels && getLevel(level).empty())
        ++level;
    if (numColumns <= 0)
        return level;

    for (int i = 0; i < numColumns; ++i)
        out[i] = {};
    if (sampleRate <= 0.0 || secondsPerColumn <= 0.0 || channel < 0 || channel >= numChannels)
        return level;

    const auto spp = static_cast<juce::int64>(levelSamplesPerPeak[static_cast<size_t>(level)]);
    const auto available = juce::jmin(getNumPeaks(level), (readySamples + spp - 1) / spp);
    const auto& values = getLevel(level);
    const auto stride = static_cast<size_t>(numChannels * 2);
    const auto startSample = startSeconds * sampleRate;

    for (int i = 0; i < numColumns; ++i)
    {
        const auto a = static_cast<juce::int64>(std::floor(startSample + spc * i));
        auto b = static_cast<juce::int64>(std::floor(startSample + spc * (i + 1)));
        b = juce::jmax(b, a + 1);
        if (b <= 0 || a >= readySamples)
            continue;

        const auto p0 = juce::jmax<juce::int64>(0, a) / spp;
        const auto p1 = juce::jmin(available, (juce::jmin(b, lengthSamples) + spp - 1) / spp);
        if (p1 <= p0)
            continue;

        auto index = static_cast<size_t>(p0) * stride + static_cast<size_t>(channel * 2);
        auto lo = values[index], hi = values[index + 1];
        for (auto p = p0 + 1; p < p1; ++p)
        {
            index += stride;
            lo = juce::jmin(lo, values[index]);
            hi = juce::jmax(hi, values[index + 1]);
        }
        out[i] = {fromStored(lo), fromStored(hi), true};
    }
    return level;
}

} // namespace gedit::io
