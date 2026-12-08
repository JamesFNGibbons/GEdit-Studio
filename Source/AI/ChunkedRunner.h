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
    hann,
    /** Demucs' and Unblend's split weight (unblend/apply.py `_split_weight`, transition power 1): rising
        1, 2 .. chunkLength / 2, then falling back to 1, divided by its peak. Never zero. */
    triangular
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
    /** Samples from one chunk's start to the next. 0 (the default) uses chunkLength / numOverlap;
        Unblend's split_overlap of 0.25 is int(chunkLength * 0.75), which no whole numOverlap gives.
        Clamped to 1..chunkLength. */
    int stepLength = 0;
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

    Memory: runStream() keeps one input chunk, a window of the input (about chunkLength samples),
    one set of chunk outputs, one chunk of overlap-added output per stem and a chunkLength
    window-sum buffer, all reused from chunk to chunk and run to run. Each stretch of output is
    normalised and handed on as soon as no later chunk reaches it, so nothing full-length is held
    (issue #102). run() is runStream() over buffers, so it also holds the input and the output
    stems (numStems x channels x length floats: about 1.3 GB for 6 stereo stems of a 10-minute
    track at 44.1 kHz).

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

    /** Samples between chunk starts: stepLength if set, else chunkLength / numOverlap (at least 1). Any
        thread. */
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
        cancelled (checked before every chunk), or core::MemoryGuard::check()'s failure if the
        computer runs short of memory (also checked before every chunk). On failure `stems` is
        unspecified. Worker thread. */
    juce::Result run(const juce::AudioBuffer<float>& input, const ProcessChunk& process,
                     std::vector<juce::AudioBuffer<float>>& stems, core::JobContext& context);

    /** Supplies the input for runStream(), in order: fills `numSamples` samples of `dest` (which has
        the run's channel count) from `destStart` with the next part of the input. Return a failed
        Result to stop the run. */
    using ReadInput = std::function<juce::Result(juce::AudioBuffer<float>& dest, int destStart, int numSamples)>;

    /** Takes finished output from runStream(), in order: the next `numSamples` samples of every
        stem, at `startSample` of the matching buffer in `stems` (owned by the runner, valid during
        the call). Return a failed Result to stop the run. */
    using WriteStems = std::function<juce::Result(const std::vector<juce::AudioBuffer<float>>& stems, int startSample,
                                                  int numSamples)>;

    /** run() for an input too long to hold: `length` samples of `numChannels` channels are pulled
        through `readInput` (each once, in order) and every stem goes out through `writeOutput` as soon as it is
        final, exactly `length` samples of each in all. The results are bit-identical to run()'s.
        Progress, cancellation and failures as run(). Worker thread. */
    juce::Result runStream(int numChannels, int length, const ReadInput& readInput, const ProcessChunk& process,
                           const WriteStems& writeOutput, core::JobContext& context);

    /** Fills `numSamples` samples of `dest` from `destStart` with input samples [position,
        position + numSamples) (zeros past the end), in any order. Return a failed Result to stop. */
    using ReadInputAt =
        std::function<juce::Result(juce::AudioBuffer<float>& dest, int destStart, int position, int numSamples)>;

    /** Takes finished output for samples [position, position + numSamples) of every stem, at
        `startSample` of the matching buffer in `stems` (owned by the runner, valid during the
        call). Each sample is written exactly once, in any order. Return a failed Result to stop. */
    using WriteStemsAt = std::function<juce::Result(const std::vector<juce::AudioBuffer<float>>& stems, int startSample,
                                                    int position, int numSamples)>;

    /** The chunk whose finished output includes input sample `sample` of an input `length` long:
        where a run should start to have that sample early. Any thread. */
    int getChunkAt(int sample, int length) const noexcept;

    /** runStream() starting at chunk `firstChunk` (clamped) and wrapping round: chunks firstChunk to
        the last, then 0 to firstChunk - 1, so the output from firstChunk's stretch on is ready first
        ("instant stems" from the playhead). The output is bit-identical to runStream()'s, written
        at its positions out of order.

        How: from firstChunk on, the overlap-add starts fresh, which is exactly the in-order sum
        for every stretch no earlier chunk reaches; the stretches of the first few chunks (those the
        chunks before firstChunk still reach: ceil(chunkLength / step) - 1 of them) aren't written
        then, and those chunks' raw outputs are kept (one chunk of outputs each: 28 MB for
        BS-RoFormer SW). After the wrap, chunks 0 to firstChunk - 1 run in order from a fresh sum
        and the kept outputs are added again in order, without another model call, so every sum
        is made in the same order as in runStream(). The input is read where it is needed (once per
        chunk, and the overlap again after the wrap). Worker thread. */
    juce::Result runFrom(int numChannels, int length, int firstChunk, const ReadInputAt& readInput,
                         const ProcessChunk& process, const WriteStemsAt& writeOutput, core::JobContext& context);

private:
    juce::Result runOrdered(int numChannels, int length, int firstChunk, const ReadInputAt& readInput,
                            const ProcessChunk& process, const WriteStemsAt& writeOutput, core::JobContext& context);

    ChunkSettings settings;
    int step = 1;
    std::vector<float> window;

    // Reused between chunks and runs.
    juce::AudioBuffer<float> chunk;
    std::vector<juce::AudioBuffer<float>> chunkStems;
    std::vector<float> chunkWindow;
    std::vector<double> weights; // window sums for padded positions [chunkStart, chunkStart + chunkLength)
    std::vector<juce::AudioBuffer<float>> sums; // overlap-added output, positions as `weights`
    juce::AudioBuffer<float> history;           // input samples [historyStart, historyStart + historyCount)
    std::vector<std::vector<juce::AudioBuffer<float>>> held; // runFrom(): kept chunk outputs

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChunkedRunner)
};

} // namespace gedit::ai
