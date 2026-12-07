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

#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <vector>

namespace gedit::core
{
class JobContext;
}

namespace gedit::ai
{

/** The weighting applied to each chunk's output before it is overlap-added. */
enum class ChunkWindow
{
    /** MSST's `_getWindowingArray`: 1 in the middle with linear fades of fadeLength at each end.
        Keeps most of each chunk at full weight. The default, as the MSST models were tuned with it. */
    fade,
    /** A periodic Hann window over the whole chunk: the smoothest cross-fade. */
    hann
};

/** How ChunkedRunner splits audio into chunks. */
struct ChunkSettings
{
    /** Samples per model call (the model's chunk size, e.g. 352800 = 8 s at 44.1 kHz). */
    int chunkLength = 0;
    /** How many chunks cover each sample (MSST's `num_overlap`): chunks start every
        chunkLength / numOverlap samples. 1 means no overlap. */
    int numOverlap = 2;
    /** Outputs the model makes per chunk (e.g. 4 for bass / drums / other / vocals). */
    int numStems = 1;
    ChunkWindow window = ChunkWindow::fade;
    /** Fade length for ChunkWindow::fade; 0 uses chunkLength / 10, as MSST does. */
    int fadeLength = 0;
};

/** Runs a model over audio far longer than its chunk size, in overlapping chunks joined without
    seams. This is MSST's `demix` loop (generic mode), restructured to keep memory bounded:

    1. The input is reflect-padded by border = chunkLength - step at each end (when it is longer
       than 2 x border, as MSST requires), so the real start and end are covered by as many chunks
       as every other sample. The padding is read on the fly; the input is never copied.
    2. Chunks start every step = chunkLength / numOverlap samples of the padded signal. A chunk
       that runs past the end is completed by reflection if more than half of it is real audio,
       otherwise with zeros (MSST again).
    3. Each chunk goes through `process`, which turns one chunk into numStems outputs of the same
       size. It knows nothing about the chunking, so it can wrap a waveform model (SCNet,
       HT Demucs) or an STFT-domain one (dsp::Stft -> session -> dsp::Istft) alike.
    4. Each output is multiplied by the window (the first chunk's leading half and the last chunks'
       trailing halves are set to 1, like MSST, so the edges never divide by a tiny weight) and
       added into the result; the result is divided by the sum of the windows that covered each
       sample. Weighting by the window sum makes the join exact for any window: where the model is
       the identity, so is the chunked run.

    Memory: besides the output stems (numStems x channels x length floats, which the caller needs
    anyway: about 1.3 GB for 6 stereo stems of a 10-minute track at 44.1 kHz), the runner keeps one
    input chunk, one set of chunk outputs and a chunkLength window-sum buffer, all reused from chunk
    to chunk and run to run. Window sums are normalised as soon as each region is complete, so no
    full-length weight buffer or padded copy is ever made.

    Progress (0..1, rising after each chunk) and cancellation go through core::JobContext.

    Threads: worker thread only (inside a core::Job), never the message or audio thread. One run at
    a time per instance. */
class ChunkedRunner
{
public:
    /** Turns `chunk` (channels x chunkLength) into `stems`: numStems buffers that arrive already
        sized channels x chunkLength, every sample of which it must write. It must not resize them.
        Return a failed Result (e.g. the session's, or core::Job::cancelledResult()) to stop. */
    using ProcessChunk = std::function<juce::Result(const juce::AudioBuffer<float>& chunk,
                                                    std::vector<juce::AudioBuffer<float>>& stems)>;

    /** Any thread. */
    explicit ChunkedRunner(const ChunkSettings& settings);

    /** chunkLength / numOverlap (at least 1). Any thread. */
    int getStep() const noexcept { return step; }

    /** Padding at each end for an input of `length` samples: chunkLength - step, or 0 when the
        input is too short to reflect that far (length <= 2 x that). Any thread. */
    int getPadding(int length) const noexcept;

    /** Model calls a run over `length` samples makes. Any thread. */
    int getNumChunks(int length) const noexcept;

    /** The window applied to an interior chunk's output, before the edge adjustments. Any thread. */
    const std::vector<float>& getWindow() const noexcept { return window; }

    /** Processes `input` (any number of channels) chunk by chunk into `stems` (resized to
        numStems buffers of input channels x input length). Returns ok, the first failure from
        `process`, a failure for bad settings, or core::Job::cancelledResult() if `context` is
        cancelled (checked before every chunk). On failure `stems` is unspecified. Worker thread. */
    juce::Result run(const juce::AudioBuffer<float>& input, const ProcessChunk& process,
                     std::vector<juce::AudioBuffer<float>>& stems, core::JobContext& context);

private:
    ChunkSettings settings;
    int step = 1;
    std::vector<float> window;

    // Reused between chunks and runs.
    juce::AudioBuffer<float> chunk;
    std::vector<juce::AudioBuffer<float>> chunkStems;
    std::vector<float> chunkWindow;
    std::vector<double> weights; // window sums for padded positions [chunkStart, chunkStart + chunkLength)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChunkedRunner)
};

} // namespace gedit::ai
