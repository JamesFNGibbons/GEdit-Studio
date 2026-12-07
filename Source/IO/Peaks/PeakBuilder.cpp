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

#include "IO/Peaks/PeakBuilder.h"

namespace gedit::io
{

PeakBuilder::PeakBuilder(double sampleRate, int numChannels, juce::int64 lengthSamples)
    : data(sampleRate, numChannels, lengthSamples)
{
    for (int level = 0; level < PeakData::numLevels; ++level)
        data.getLevel(level).reserve(static_cast<size_t>(data.getExpectedPeaks(level) * data.getNumChannels() * 2));
}

void PeakBuilder::process(const float* const* channels, int numSamples)
{
    numSamples = static_cast<int>(juce::jmin<juce::int64>(numSamples, data.getLengthSamples() - processed));
    if (numSamples <= 0)
        return;

    const auto numChannels = data.getNumChannels();
    constexpr auto spp = PeakData::levelSamplesPerPeak[0];
    int done = 0;

    while (done < numSamples)
    {
        // Up to the end of the open level-0 peak.
        const auto n = juce::jmin(numSamples - done, spp - openCount);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax(channels[ch] + done, n);
            openMin[static_cast<size_t>(ch)] =
                openCount == 0 ? range.getStart() : juce::jmin(openMin[static_cast<size_t>(ch)], range.getStart());
            openMax[static_cast<size_t>(ch)] =
                openCount == 0 ? range.getEnd() : juce::jmax(openMax[static_cast<size_t>(ch)], range.getEnd());
        }
        openCount += n;
        done += n;

        if (openCount == spp)
            flush(0);
    }

    processed += numSamples;
    data.setReadySamples(processed);
}

void PeakBuilder::flush(int level)
{
    std::array<std::int16_t, PeakData::maxChannels * 2> peak{};
    const auto numChannels = static_cast<size_t>(data.getNumChannels());

    if (level == 0)
    {
        if (openCount == 0)
            return;
        for (size_t ch = 0; ch < numChannels; ++ch)
        {
            peak[ch * 2] = PeakData::toStored(openMin[ch]);
            peak[ch * 2 + 1] = PeakData::toStored(openMax[ch]);
        }
        openCount = 0;
    }
    else
    {
        if (pendingCount[static_cast<size_t>(level)] == 0)
            return;
        peak = pending[static_cast<size_t>(level)];
        pendingCount[static_cast<size_t>(level)] = 0;
    }

    addPeak(level, peak.data());
}

void PeakBuilder::addPeak(int level, const std::int16_t* minMax)
{
    const auto numValues = static_cast<size_t>(data.getNumChannels() * 2);
    auto& values = data.getLevel(level);
    values.insert(values.end(), minMax, minMax + numValues);

    // Fold into the next level's open peak; close it after levelRatio peaks.
    const auto next = level + 1;
    if (next >= PeakData::numLevels)
        return;

    auto& open = pending[static_cast<size_t>(next)];
    auto& count = pendingCount[static_cast<size_t>(next)];
    for (size_t i = 0; i < numValues; i += 2)
    {
        open[i] = count == 0 ? minMax[i] : juce::jmin(open[i], minMax[i]);
        open[i + 1] = count == 0 ? minMax[i + 1] : juce::jmax(open[i + 1], minMax[i + 1]);
    }
    if (++count == PeakData::levelRatio)
        flush(next);
}

void PeakBuilder::finish()
{
    // Close the open peaks bottom-up, so each partial peak is folded into the level above first.
    for (int level = 0; level < PeakData::numLevels; ++level)
        flush(level);

    // A reader that delivered fewer samples than it declared: the data covers what was read.
    if (processed < data.getLengthSamples())
        data = [&]
        {
            PeakData shorter(data.getSampleRate(), data.getNumChannels(), processed);
            for (int level = 0; level < PeakData::numLevels; ++level)
                shorter.getLevel(level) = std::move(data.getLevel(level));
            return shorter;
        }();
    data.setReadySamples(data.getLengthSamples());
}

juce::Result PeakBuilder::readAll(juce::AudioFormatReader& reader, PeakData& out, const std::atomic<bool>* cancel,
                                  const PartialCallback& onPartial, double partialEveryProportion)
{
    const auto length = reader.lengthInSamples;
    const auto numChannels = juce::jlimit(1, PeakData::maxChannels, static_cast<int>(reader.numChannels));
    if (length <= 0 || reader.sampleRate <= 0.0 || reader.numChannels == 0)
        return juce::Result::fail("The file has no audio.");

    PeakBuilder builder(reader.sampleRate, numChannels, length);

    // A multiple of 128 so blocks line up with level-0 peaks.
    constexpr int blockSize = 1 << 16;
    juce::AudioBuffer<float> buffer(numChannels, blockSize);
    const auto partialEvery = juce::jmax<juce::int64>(
        blockSize, static_cast<juce::int64>(static_cast<double>(length) * partialEveryProportion));
    auto nextPartial = partialEvery;

    for (juce::int64 position = 0; position < length; position += blockSize)
    {
        if (cancel != nullptr && cancel->load())
            return juce::Result::fail("Cancelled.");

        const auto n = static_cast<int>(juce::jmin<juce::int64>(blockSize, length - position));
        if (!reader.read(buffer.getArrayOfWritePointers(), numChannels, position, n))
            return juce::Result::fail("The file could not be read.");
        builder.process(buffer.getArrayOfReadPointers(), n);

        if (onPartial && position + n >= nextPartial && position + n < length)
        {
            onPartial(builder.snapshot(), static_cast<double>(position + n) / static_cast<double>(length));
            nextPartial += partialEvery;
        }
    }

    builder.finish();
    out = builder.take();
    return juce::Result::ok();
}

juce::Result PeakBuilder::readPreview(juce::AudioFormatReader& reader, PeakData& out, const std::atomic<bool>* cancel,
                                      int windowSamples)
{
    const auto length = reader.lengthInSamples;
    const auto numChannels = juce::jlimit(1, PeakData::maxChannels, static_cast<int>(reader.numChannels));
    if (length <= 0 || reader.sampleRate <= 0.0 || reader.numChannels == 0)
        return juce::Result::fail("The file has no audio.");

    constexpr auto top = PeakData::numLevels - 1;
    constexpr auto spp = static_cast<juce::int64>(PeakData::levelSamplesPerPeak[static_cast<size_t>(top)]);
    windowSamples = static_cast<int>(juce::jlimit<juce::int64>(1, spp, windowSamples));

    PeakData preview(reader.sampleRate, numChannels, length);
    auto& values = preview.getLevel(top);
    values.reserve(static_cast<size_t>(preview.getExpectedPeaks(top) * numChannels * 2));
    juce::AudioBuffer<float> buffer(numChannels, windowSamples);

    for (juce::int64 start = 0; start < length; start += spp)
    {
        if (cancel != nullptr && cancel->load())
            return juce::Result::fail("Cancelled.");

        const auto n = static_cast<int>(juce::jmin<juce::int64>(windowSamples, length - start));
        if (!reader.read(buffer.getArrayOfWritePointers(), numChannels, start, n))
            return juce::Result::fail("The file could not be read.");
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax(buffer.getReadPointer(ch), n);
            values.push_back(PeakData::toStored(range.getStart()));
            values.push_back(PeakData::toStored(range.getEnd()));
        }
    }

    preview.setApproximate(true);
    preview.setReadySamples(length);
    out = std::move(preview);
    return juce::Result::ok();
}

} // namespace gedit::io
