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

#include "AI/ChunkedRunner.h"

#include "Core/Jobs/Job.h"
#include "DSP/Primitives/Reflect.h"
#include "DSP/Spectral/Stft.h"

#include <algorithm>

namespace gedit::ai
{

namespace
{
// A window sum below this counts as uncovered (only possible in padding that is thrown away).
constexpr double minWeight = 1.0e-9;
} // namespace

ChunkedRunner::ChunkedRunner(const ChunkSettings& settingsToUse) : settings(settingsToUse)
{
    const auto length = juce::jmax(0, settings.chunkLength);
    step = juce::jmax(1, length / juce::jmax(1, settings.numOverlap));
    window.assign(static_cast<size_t>(length), 1.0f);

    if (settings.numOverlap <= 1 || length < 2)
        return; // butt-joined chunks: no cross-fade

    if (settings.window == ChunkWindow::hann)
    {
        const auto hann = dsp::Stft::makePeriodicHann(length);
        for (size_t i = 0; i < hann.size(); ++i)
            window[i] = static_cast<float>(hann[i]);
    }
    else
    {
        // MSST: fadein = linspace(0, 1, fade), fadeout = linspace(1, 0, fade).
        const auto fade = juce::jmin(length / 2, settings.fadeLength > 0 ? settings.fadeLength : length / 10);
        if (fade >= 2)
            for (int i = 0; i < fade; ++i)
            {
                const auto ramp = static_cast<float>(i) / static_cast<float>(fade - 1);
                window[static_cast<size_t>(i)] *= ramp;
                window[static_cast<size_t>(length - 1 - i)] *= ramp;
            }
    }
}

int ChunkedRunner::getPadding(int length) const noexcept
{
    const auto border = settings.chunkLength - step;
    return (border > 0 && length > 2 * border) ? border : 0;
}

int ChunkedRunner::getNumChunks(int length) const noexcept
{
    if (length <= 0)
        return 0;
    const auto padded = length + 2 * getPadding(length);
    return (padded + step - 1) / step;
}

juce::Result ChunkedRunner::run(const juce::AudioBuffer<float>& input, const ProcessChunk& process,
                                std::vector<juce::AudioBuffer<float>>& stems, core::JobContext& context)
{
    const auto chunkLength = settings.chunkLength;
    const auto numStems = settings.numStems;
    const auto numChannels = input.getNumChannels();
    const auto length = input.getNumSamples();

    if (chunkLength <= 0 || numStems <= 0 || settings.numOverlap <= 0 || settings.numOverlap > chunkLength ||
        numChannels <= 0 || !process)
        return juce::Result::fail("The separation model's chunk settings are invalid.");

    stems.resize(static_cast<size_t>(numStems));
    for (auto& stem : stems)
    {
        stem.setSize(numChannels, length, false, false, true);
        stem.clear();
    }
    if (length == 0)
    {
        context.setProgress(1.0);
        return juce::Result::ok();
    }

    chunk.setSize(numChannels, chunkLength, false, false, true);
    chunkStems.resize(static_cast<size_t>(numStems));
    for (auto& stem : chunkStems)
        stem.setSize(numChannels, chunkLength, false, false, true);
    chunkWindow.resize(static_cast<size_t>(chunkLength));
    weights.assign(static_cast<size_t>(chunkLength), 0.0);

    const auto pad = getPadding(length);
    const auto paddedLength = length + 2 * pad;
    const auto numChunks = getNumChunks(length);

    // Divides the finished output samples at padded positions [from, to) by their window sums;
    // `weights` holds the sums for positions from chunkStart on.
    const auto normalise = [&](int chunkStart, int from, int to)
    {
        for (int p = from; p < to; ++p)
        {
            const auto out = p - pad;
            if (out < 0 || out >= length)
                continue;
            const auto weight = weights[static_cast<size_t>(p - chunkStart)];
            const auto scale = weight > minWeight ? static_cast<float>(1.0 / weight) : 0.0f;
            for (auto& stem : stems)
                for (int ch = 0; ch < numChannels; ++ch)
                    stem.getWritePointer(ch)[out] *= scale;
        }
    };

    for (int index = 0; index < numChunks; ++index)
    {
        if (context.isCancelled())
            return core::Job::cancelledResult();

        const auto start = index * step;
        const auto segment = juce::jmin(chunkLength, paddedLength - start); // real (or border) samples

        // The chunk: the padded signal read on the fly, completed past its end like MSST does.
        const auto reflectTail = segment > chunkLength / 2;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* in = input.getReadPointer(ch);
            auto* dest = chunk.getWritePointer(ch);
            for (int j = 0; j < segment; ++j)
                dest[j] = in[dsp::reflectIndex(start + j - pad, length)];
            for (int j = segment; j < chunkLength; ++j)
                dest[j] = reflectTail ? dest[dsp::reflectIndex(j, segment)] : 0.0f;
        }

        const auto result = process(chunk, chunkStems);
        if (result.failed())
            return result;
        if (static_cast<int>(chunkStems.size()) != numStems)
            return juce::Result::fail("The separation model returned the wrong number of stems.");
        for (const auto& stem : chunkStems)
            if (stem.getNumChannels() != numChannels || stem.getNumSamples() != chunkLength)
                return juce::Result::fail("The separation model returned audio of the wrong size.");

        // This chunk's window, with the outer halves of the edge chunks at full weight.
        std::copy(window.begin(), window.end(), chunkWindow.begin());
        const auto isFirst = index == 0;
        const auto isLast = start + chunkLength >= paddedLength;
        if (isFirst)
            std::fill(chunkWindow.begin(), chunkWindow.begin() + chunkLength / 2, 1.0f);
        if (isLast)
            std::fill(chunkWindow.begin() + chunkLength / 2, chunkWindow.end(), 1.0f);

        // Overlap-add the part of the chunk that lands in the output.
        const auto from = juce::jmax(0, pad - start);
        const auto to = juce::jmin(segment, pad + length - start);
        for (int s = 0; s < numStems; ++s)
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* source = chunkStems[static_cast<size_t>(s)].getReadPointer(ch);
                auto* dest = stems[static_cast<size_t>(s)].getWritePointer(ch);
                for (int j = from; j < to; ++j)
                    dest[start - pad + j] += source[j] * chunkWindow[static_cast<size_t>(j)];
            }
        for (int j = 0; j < segment; ++j)
            weights[static_cast<size_t>(j)] += chunkWindow[static_cast<size_t>(j)];

        if (index == numChunks - 1)
        {
            normalise(start, start, start + segment); // everything left is complete
        }
        else
        {
            // No later chunk reaches before start + step: those samples are final.
            normalise(start, start, start + step);
            std::copy(weights.begin() + step, weights.end(), weights.begin());
            std::fill(weights.end() - step, weights.end(), 0.0);
        }

        context.setProgress(static_cast<double>(index + 1) / static_cast<double>(numChunks));
    }

    return juce::Result::ok();
}

} // namespace gedit::ai
