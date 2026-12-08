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

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace gedit::dsp
{

/** The streaming frame of every restoration module (declip, declick, decrackle, dehum, dehiss).

    A stage processes audio in place, in calls of any size, and its output is its input delayed by
    exactly getLatencySamples(). Internally it works on fixed blocks aligned to the start of the
    stream, so the result never depends on how the caller splits the audio into calls: the same
    input gives bit-identical output for any call sizes. That is what makes restoration
    deterministic across preview regions, file block sizes and reruns.

    For each block the subclass sees a work buffer per channel laid out as

        [ history (H) | block (F) | lookahead (L) ]

    - history: the H samples before the block. With historyIsOutput, these are the stage's own
      (restored) output, which is what AR models want as context; otherwise the raw input.
    - block: the F samples to produce now.
    - lookahead: the next L input samples. A subclass may modify them in place (a click that
      straddles the block end is repaired once, and the next block sees it repaired).

    The subclass writes F samples to `out` (pre-filled with a copy of the block). Its latency is
    F + L plus any `extraLatency` the subclass itself introduces (e.g. an STFT's overlap-add delay).
    The stream starts with H samples of silence as history; the caller flushes the end by feeding
    getLatencySamples() samples of silence.

    Memory is O(channels * (H + F + L)), whatever the stream length. Offline: owned by one worker
    thread. */
class RestorationStage
{
public:
    RestorationStage(int numChannelsToUse, int blockSizeToUse, int historySizeToUse, int lookaheadSizeToUse,
                     bool historyIsOutputToUse, int extraLatencyToUse = 0);
    virtual ~RestorationStage();

    /** Output sample t is the processed input sample t - getLatencySamples(). */
    int getLatencySamples() const noexcept { return blockSize + lookaheadSize + extraLatency; }

    int getNumChannels() const noexcept { return numChannels; }

    /** Processes numSamples samples of every channel in place. Worker thread. */
    void process(float* const* channels, int numSamples);

protected:
    /** Produces one block; see the class description for the layout. `work` and `out` each hold
        getNumChannels() channel pointers. */
    virtual void processBlock(float* const* work, float* const* out) = 0;

    int getBlockSize() const noexcept { return blockSize; }
    int getHistorySize() const noexcept { return historySize; }
    int getLookaheadSize() const noexcept { return lookaheadSize; }
    int getWorkSize() const noexcept { return historySize + blockSize + lookaheadSize; }

    /** Stream position (in the stage's input) of work[historySize] for the block being processed. */
    juce::int64 getBlockStart() const noexcept { return blockIndex * blockSize; }

private:
    const int numChannels, blockSize, historySize, lookaheadSize, extraLatency;
    const bool historyIsOutput;
    juce::AudioBuffer<float> workBuffer, outBuffer, queueBuffer;
    int fill = 0, queueRead = 0, queueCount = 0;
    juce::int64 blockIndex = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestorationStage)
};

} // namespace gedit::dsp
