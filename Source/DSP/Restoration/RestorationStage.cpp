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

#include "DSP/Restoration/RestorationStage.h"

#include <algorithm>
#include <cstring>

namespace gedit::dsp
{

namespace
{

void writeRing(float* ring, int capacity, int position, const float* source, int count)
{
    const int first = std::min(count, capacity - position);
    juce::FloatVectorOperations::copy(ring + position, source, first);
    if (count > first)
        juce::FloatVectorOperations::copy(ring, source + first, count - first);
}

void readRing(const float* ring, int capacity, int position, float* destination, int count)
{
    const int first = std::min(count, capacity - position);
    juce::FloatVectorOperations::copy(destination, ring + position, first);
    if (count > first)
        juce::FloatVectorOperations::copy(destination + first, ring, count - first);
}

} // namespace

RestorationStage::RestorationStage(int numChannelsToUse, int blockSizeToUse, int historySizeToUse,
                                   int lookaheadSizeToUse, bool historyIsOutputToUse, int extraLatencyToUse)
    : numChannels(std::max(1, numChannelsToUse)),
      blockSize(std::max(1, blockSizeToUse)),
      historySize(std::max(0, historySizeToUse)),
      lookaheadSize(std::max(0, lookaheadSizeToUse)),
      extraLatency(std::max(0, extraLatencyToUse)),
      historyIsOutput(historyIsOutputToUse)
{
    workBuffer.setSize(numChannels, historySize + blockSize + lookaheadSize);
    workBuffer.clear();
    outBuffer.setSize(numChannels, blockSize);
    outBuffer.clear();

    // The queue starts with F + L samples of silence: the stage's base latency.
    queueBuffer.setSize(numChannels, 2 * (blockSize + lookaheadSize) + blockSize);
    queueBuffer.clear();
    queueCount = blockSize + lookaheadSize;
}

RestorationStage::~RestorationStage() = default;

void RestorationStage::process(float* const* channels, int numSamples)
{
    const int capacity = queueBuffer.getNumSamples();
    const int span = blockSize + lookaheadSize;
    auto* const* workData = workBuffer.getArrayOfWritePointers();
    auto* const* outData = outBuffer.getArrayOfWritePointers();
    auto* const* queueData = queueBuffer.getArrayOfWritePointers();

    int done = 0;
    while (done < numSamples)
    {
        const int count = std::min(span - fill, numSamples - done);
        for (int ch = 0; ch < numChannels; ++ch)
            juce::FloatVectorOperations::copy(workData[ch] + historySize + fill, channels[ch] + done, count);
        fill += count;

        if (fill == span)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                juce::FloatVectorOperations::copy(outData[ch], workData[ch] + historySize, blockSize);

            processBlock(workData, outData);
            ++blockIndex;

            const int writePosition = (queueRead + queueCount) % capacity;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                writeRing(queueData[ch], capacity, writePosition, outData[ch], blockSize);
                if (historyIsOutput)
                    juce::FloatVectorOperations::copy(workData[ch] + historySize, outData[ch], blockSize);
                // Slide by one block: the new history is the end of history + block, and the
                // lookahead (with any repairs made to it) becomes the start of the next block.
                std::memmove(workData[ch], workData[ch] + blockSize,
                             static_cast<size_t>(historySize + lookaheadSize) * sizeof(float));
            }
            queueCount += blockSize;
            fill = lookaheadSize;
        }

        jassert(queueCount >= count);
        for (int ch = 0; ch < numChannels; ++ch)
            readRing(queueData[ch], capacity, queueRead, channels[ch] + done, count);
        queueRead = (queueRead + count) % capacity;
        queueCount -= count;
        done += count;
    }
}

} // namespace gedit::dsp
