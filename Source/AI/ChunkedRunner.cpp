/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "AI/ChunkedRunner.h"

#include "Core/Jobs/Job.h"
#include "Core/MemoryGuard.h"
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
    step = settings.stepLength > 0 ? juce::jlimit(1, juce::jmax(1, length), settings.stepLength)
                                   : juce::jmax(1, length / juce::jmax(1, settings.numOverlap));
    window.assign(static_cast<size_t>(length), 1.0f);

    if (step >= length || length < 2)
        return; // butt-joined chunks: no cross-fade

    if (settings.window == ChunkWindow::hann)
    {
        const auto hann = dsp::Stft::makePeriodicHann(length);
        for (size_t i = 0; i < hann.size(); ++i)
            window[i] = static_cast<float>(hann[i]);
    }
    else if (settings.window == ChunkWindow::triangular)
    {
        // unblend/apply.py: cat(arange(1, half + 1), arange(length - half, 0, -1)) / max.
        const auto half = length / 2;
        const auto peak = static_cast<float>(juce::jmax(half, length - half));
        for (int i = 0; i < length; ++i)
            window[static_cast<size_t>(i)] = static_cast<float>(i < half ? i + 1 : length - i) / peak;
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
    const auto numChannels = input.getNumChannels();
    const auto length = input.getNumSamples();

    if (settings.chunkLength <= 0 || settings.numStems <= 0 || settings.numOverlap <= 0 ||
        settings.numOverlap > settings.chunkLength || numChannels <= 0 || !process)
        return juce::Result::fail("The separation model's chunk settings are invalid.");

    stems.resize(static_cast<size_t>(settings.numStems));
    for (auto& stem : stems)
    {
        stem.setSize(numChannels, length, false, false, true);
        stem.clear();
    }

    int readPosition = 0, writePosition = 0;
    const auto readInput = [&input, &readPosition, length](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        const auto available = juce::jlimit(0, count, length - readPosition);
        for (int ch = 0; ch < dest.getNumChannels(); ++ch)
        {
            if (available > 0)
                dest.copyFrom(ch, destStart, input, ch, readPosition, available);
            if (available < count)
                dest.clear(ch, destStart + available, count - available);
        }
        readPosition += available;
        return juce::Result::ok();
    };
    const auto writeOutput = [&stems, &writePosition, length](const std::vector<juce::AudioBuffer<float>>& finished,
                                                              int startSample, int count)
    {
        if (count > length - writePosition || finished.size() != stems.size())
            return juce::Result::fail("The chunked run produced the wrong amount of audio.");
        for (size_t s = 0; s < stems.size(); ++s)
            for (int ch = 0; ch < stems[s].getNumChannels(); ++ch)
                stems[s].copyFrom(ch, writePosition, finished[s], ch, startSample, count);
        writePosition += count;
        return juce::Result::ok();
    };

    return runStream(numChannels, length, readInput, process, writeOutput, context);
}

juce::Result ChunkedRunner::runStream(int numChannels, int length, const ReadInput& readInput,
                                      const ProcessChunk& process, const WriteStems& writeOutput,
                                      core::JobContext& context)
{
    if (!readInput || !writeOutput)
        return juce::Result::fail("The separation model's chunk settings are invalid.");

    // In order from the first chunk, the input is read and the output written strictly in order.
    int nextRead = 0;
    const ReadInputAt readAt =
        [&readInput, &nextRead](juce::AudioBuffer<float>& dest, int destStart, int position, int count)
    {
        if (position != nextRead)
            return juce::Result::fail("The chunked run read its input out of order.");
        nextRead += count;
        return readInput(dest, destStart, count);
    };
    const WriteStemsAt writeAt =
        [&writeOutput](const std::vector<juce::AudioBuffer<float>>& stems, int startSample, int position, int count)
    {
        juce::ignoreUnused(position);
        return writeOutput(stems, startSample, count);
    };
    return runOrdered(numChannels, length, 0, readAt, process, writeAt, context);
}

juce::Result ChunkedRunner::runFrom(int numChannels, int length, int firstChunk, const ReadInputAt& readInput,
                                    const ProcessChunk& process, const WriteStemsAt& writeOutput,
                                    core::JobContext& context)
{
    return runOrdered(numChannels, length, firstChunk, readInput, process, writeOutput, context);
}

int ChunkedRunner::getChunkAt(int sample, int length) const noexcept
{
    const auto numChunks = getNumChunks(length);
    if (numChunks <= 0)
        return 0;
    // Chunk i finishes padded positions [i * step, (i + 1) * step).
    return juce::jlimit(0, numChunks - 1, (juce::jlimit(0, length - 1, sample) + getPadding(length)) / step);
}

juce::Result ChunkedRunner::runOrdered(int numChannels, int length, int firstChunkWanted, const ReadInputAt& readInput,
                                       const ProcessChunk& process, const WriteStemsAt& writeOutput,
                                       core::JobContext& context)
{
    const auto chunkLength = settings.chunkLength;
    const auto numStems = settings.numStems;

    if (chunkLength <= 0 || numStems <= 0 || settings.numOverlap <= 0 || settings.numOverlap > chunkLength ||
        numChannels <= 0 || length < 0 || !process || !readInput || !writeOutput)
        return juce::Result::fail("The separation model's chunk settings are invalid.");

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
    sums.resize(static_cast<size_t>(numStems));
    for (auto& sum : sums)
    {
        sum.setSize(numChannels, chunkLength, false, false, true);
        sum.clear();
    }
    history.setSize(numChannels, chunkLength + 1, false, false, true);
    int historyStart = 0, historyCount = 0; // input samples held in `history`

    const auto pad = getPadding(length);
    const auto paddedLength = length + 2 * pad;
    const auto numChunks = getNumChunks(length);
    const auto firstChunk = juce::jlimit(0, numChunks - 1, firstChunkWanted);

    // How many chunks reach into one chunk's finished stretch: numOverlap when step divides the
    // chunk length. The first reach - 1 chunks from firstChunk are kept for after the wrap.
    const auto reach = (chunkLength + step - 1) / step;
    const auto heldCount = firstChunk > 0 ? juce::jmin(reach - 1, numChunks - firstChunk) : 0;
    held.resize(static_cast<size_t>(heldCount));
    for (auto& outputs : held)
    {
        outputs.resize(static_cast<size_t>(numStems));
        for (auto& output : outputs)
            output.setSize(numChannels, chunkLength, false, false, true);
    }

    // Reads chunk `index` of the padded signal into `chunk`, completed past its end like MSST does.
    const auto readChunk = [&](int index) -> juce::Result
    {
        const auto start = index * step;
        const auto segment = juce::jmin(chunkLength, paddedLength - start); // real (or border) samples

        // The input this chunk reads: from start - pad on, or from the samples the end padding
        // reflects (length - 1 - pad on); up to its last real sample, or the samples the start
        // padding reflects (up to pad). Drop what no chunk reads any more and read what is new.
        const auto keepFrom = juce::jmax(0, juce::jmin(start - pad, length - 1 - pad));
        const auto needEnd = juce::jmin(length, juce::jmax(start - pad + segment, pad + 1));

        // Nothing held, or a jump back (the wrap of runFrom()): start the window afresh.
        if (historyCount == 0 || keepFrom < historyStart)
        {
            historyStart = keepFrom;
            historyCount = 0;
        }

        const auto drop = juce::jlimit(0, historyCount, keepFrom - historyStart);
        if (drop > 0)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* data = history.getWritePointer(ch);
                std::copy(data + drop, data + historyCount, data);
            }
            historyStart += drop;
            historyCount -= drop;
        }

        const auto count = needEnd - (historyStart + historyCount);
        if (count > 0)
        {
            if (history.getNumSamples() < historyCount + count)
                history.setSize(numChannels, historyCount + count, true, false, true);
            if (const auto loaded = readInput(history, historyCount, historyStart + historyCount, count);
                loaded.failed())
                return loaded;
            historyCount += count;
        }

        const auto reflectTail = segment > chunkLength / 2;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* in = history.getReadPointer(ch);
            auto* dest = chunk.getWritePointer(ch);
            for (int j = 0; j < segment; ++j)
            {
                const auto at = dsp::reflectIndex(start + j - pad, length) - historyStart;
                jassert(at >= 0 && at < historyCount);
                dest[j] = in[at];
            }
            for (int j = segment; j < chunkLength; ++j)
                dest[j] = reflectTail ? dest[dsp::reflectIndex(j, segment)] : 0.0f;
        }
        return juce::Result::ok();
    };

    // Adds chunk `index`'s `outputs` into the sums and, with `emit`, writes the stretch no later
    // chunk reaches; then moves the sums on to chunk index + 1. Called for consecutive indices.
    const auto accumulate = [&](int index, const std::vector<juce::AudioBuffer<float>>& outputs,
                                bool emit) -> juce::Result
    {
        const auto start = index * step;
        const auto segment = juce::jmin(chunkLength, paddedLength - start);

        // This chunk's window, with the outer halves of the edge chunks at full weight.
        std::copy(window.begin(), window.end(), chunkWindow.begin());
        const auto isFirst = index == 0;
        const auto isLast = start + chunkLength >= paddedLength;
        if (isFirst)
            std::fill(chunkWindow.begin(), chunkWindow.begin() + chunkLength / 2, 1.0f);
        if (isLast)
            std::fill(chunkWindow.begin() + chunkLength / 2, chunkWindow.end(), 1.0f);

        // Overlap-add the part of the chunk that lands in the output. `sums` and `weights` hold
        // padded positions [start, start + chunkLength).
        const auto from = juce::jmax(0, pad - start);
        const auto to = juce::jmin(segment, pad + length - start);
        for (int s = 0; s < numStems; ++s)
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* source = outputs[static_cast<size_t>(s)].getReadPointer(ch);
                auto* dest = sums[static_cast<size_t>(s)].getWritePointer(ch);
                for (int j = from; j < to; ++j)
                    dest[j] += source[j] * chunkWindow[static_cast<size_t>(j)];
            }
        for (int j = 0; j < segment; ++j)
            weights[static_cast<size_t>(j)] += chunkWindow[static_cast<size_t>(j)];

        // No later chunk reaches before start + step (after the last one, nothing is left): divide
        // those samples by their window sums and hand them on.
        const auto isFinal = index == numChunks - 1;
        const auto emitTo = juce::jmin(isFinal ? segment : step, pad + length - start);
        if (emit && emitTo > from)
        {
            for (int j = from; j < emitTo; ++j)
            {
                const auto weight = weights[static_cast<size_t>(j)];
                const auto scale = weight > minWeight ? static_cast<float>(1.0 / weight) : 0.0f;
                for (auto& sum : sums)
                    for (int ch = 0; ch < numChannels; ++ch)
                        sum.getWritePointer(ch)[j] *= scale;
            }
            if (const auto written = writeOutput(sums, from, start + from - pad, emitTo - from); written.failed())
                return written;
        }

        if (!isFinal)
        {
            std::copy(weights.begin() + step, weights.end(), weights.begin());
            std::fill(weights.end() - step, weights.end(), 0.0);
            for (auto& sum : sums)
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    auto* data = sum.getWritePointer(ch);
                    std::copy(data + step, data + chunkLength, data);
                    std::fill(data + chunkLength - step, data + chunkLength, 0.0f);
                }
        }
        return juce::Result::ok();
    };

    int done = 0;
    const auto runChunk = [&](int index, bool emit, std::vector<juce::AudioBuffer<float>>* keep) -> juce::Result
    {
        if (context.isCancelled())
            return core::Job::cancelledResult();

        // Stop cleanly, before the next chunk's buffers and inference, if the computer is short of
        // memory rather than pushing it into swap.
        if (const auto memory = core::MemoryGuard::check(); memory.failed())
            return memory;

        if (const auto loaded = readChunk(index); loaded.failed())
            return loaded;

        const auto result = process(chunk, chunkStems);
        if (result.failed())
            return result;
        if (static_cast<int>(chunkStems.size()) != numStems)
            return juce::Result::fail("The separation model returned the wrong number of stems.");
        for (const auto& stem : chunkStems)
            if (stem.getNumChannels() != numChannels || stem.getNumSamples() != chunkLength)
                return juce::Result::fail("The separation model returned audio of the wrong size.");

        if (keep != nullptr)
            for (size_t s = 0; s < chunkStems.size(); ++s)
                for (int ch = 0; ch < numChannels; ++ch)
                    (*keep)[s].copyFrom(ch, 0, chunkStems[s], ch, 0, chunkLength);

        if (const auto added = accumulate(index, chunkStems, emit); added.failed())
            return added;

        ++done;
        context.setProgress(static_cast<double>(done) / static_cast<double>(numChunks));
        return juce::Result::ok();
    };

    // From firstChunk to the end. The first heldCount chunks' own stretches still lack the chunks
    // before firstChunk: they are kept and written after the wrap.
    for (int index = firstChunk; index < numChunks; ++index)
    {
        const auto h = index - firstChunk;
        const bool isHeld = h < heldCount;
        if (const auto ran = runChunk(index, !isHeld, isHeld ? &held[static_cast<size_t>(h)] : nullptr); ran.failed())
            return ran;
    }

    if (firstChunk > 0)
    {
        // The wrap: from the start, in order and from a fresh sum, exactly as runStream() would ...
        std::fill(weights.begin(), weights.end(), 0.0);
        for (auto& sum : sums)
            sum.clear();
        for (int index = 0; index < firstChunk; ++index)
            if (const auto ran = runChunk(index, true, nullptr); ran.failed())
                return ran;

        // ... then the kept chunks added again in order, finishing their stretches.
        for (int h = 0; h < heldCount; ++h)
            if (const auto added = accumulate(firstChunk + h, held[static_cast<size_t>(h)], true); added.failed())
                return added;
    }

    held.clear();
    return juce::Result::ok();
}

} // namespace gedit::ai
