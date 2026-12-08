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

#include "AI/Stems.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <vector>

namespace gedit::ai
{

/** Splits a stereo mix into stems. The interface every separation model implements, so the
    separation job (engine) doesn't care which network runs, and tests can substitute a fake.

    A separator works at one sample rate (getSampleRate(), 44.1 kHz for the models we run); the caller
    resamples to and from it. Created and used on a worker thread (inside a core::Job); one separate()
    at a time. */
class Separator
{
public:
    /** Called with the proportion of separate() done, 0..1, on the calling thread. */
    using Progress = std::function<void(double)>;

    Separator() = default;
    virtual ~Separator() = default;

    /** Identifies the model (and its settings), for cache keys: "mdx-kim-vocal-2". Any thread. */
    virtual juce::String getModelId() const = 0;

    /** The rate separate() expects its input at and writes its stems at. Any thread. */
    virtual double getSampleRate() const = 0;

    /** The stems separate() produces, in order. Any thread. */
    virtual std::vector<Stem> getStems() const = 0;

    /** Where the model runs ("CoreML", "CoreML + CPU", "CPU"), for logs. Any thread. */
    virtual juce::String getProviderDescription() const = 0;

    /** Separates `mix` (two channels at getSampleRate()) into `stems`: one buffer per getStems()
        entry, each two channels and exactly as long as `mix`, sample-aligned with it. Returns
        core::Job::cancelledResult() if `cancel` becomes true. Worker thread. */
    virtual juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                                  const std::atomic<bool>* cancel, const Progress& progress) = 0;

    /** Supplies the mix for separateStream(), in order: fills `numSamples` samples of `dest` (two
        channels, at getSampleRate()) from `destStart` with the next part of the mix. Past the end of
        the mix it gives zeros. A failed Result stops the separation and is returned from it. */
    using MixReader = std::function<juce::Result(juce::AudioBuffer<float>& dest, int destStart, int numSamples)>;

    /** Takes finished stem audio from separateStream(), in order: `numSamples` new samples of every
        getStems() entry, at `startSample` of the matching (two-channel) buffer in `stems`. The buffers
        belong to the separator and are only valid during the call. A failed Result stops the
        separation and is returned from it. */
    using StemWriter = std::function<juce::Result(const std::vector<juce::AudioBuffer<float>>& stems, int startSample,
                                                  int numSamples)>;

    /** separate() for a mix too long to hold in memory: `length` samples (at getSampleRate()) are
        pulled through `readMix` and every stem is pushed through `writeStems` as soon as it is final, exactly
        `length` samples of each in all, sample-aligned with the mix. The results are the same as
        separate()'s.

        A streaming separator keeps only a window of the mix and the stems in memory (MdxSeparator:
        one model chunk). This default reads the whole mix, calls separate() and writes the stems in
        blocks, so it costs as much memory as separate(); separators that can stream override it.
        Worker thread. */
    virtual juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                        const std::atomic<bool>* cancel, const Progress& progress)
    {
        if (length < 0 || !readMix || !writeStems)
            return juce::Result::fail("The separation was set up wrongly.");

        std::vector<juce::AudioBuffer<float>> stems;
        {
            juce::AudioBuffer<float> mix(2, length);
            mix.clear();
            if (length > 0)
                if (const auto readResult = readMix(mix, 0, length); readResult.failed())
                    return readResult;
            if (const auto split = separate(mix, stems, cancel, progress); split.failed())
                return split;
        }

        if (stems.size() != getStems().size())
            return juce::Result::fail("The separator returned the wrong number of stems.");
        for (const auto& stem : stems)
            if (stem.getNumChannels() != 2 || stem.getNumSamples() < length)
                return juce::Result::fail("The separator returned stems of the wrong size.");

        constexpr int blockSize = 65536;
        for (int start = 0; start < length; start += blockSize)
            if (const auto written = writeStems(stems, start, juce::jmin(blockSize, length - start)); written.failed())
                return written;
        return juce::Result::ok();
    }

    /** Random access to the mix for separateFrom(): fills `numSamples` samples of `dest` (two
        channels) from `destStart` with mix samples [position, position + numSamples), zeros past
        the end. A failed Result stops the separation and is returned from it. */
    using MixRangeReader =
        std::function<juce::Result(juce::AudioBuffer<float>& dest, int destStart, int position, int numSamples)>;

    /** Takes finished stems from separateFrom(): samples [position, position + numSamples) of every
        getStems() entry, at `startSample` of the matching buffer in `stems` (valid during the call
        only). Each sample comes exactly once, in any order. A failed Result stops the separation. */
    using StemRangeWriter = std::function<juce::Result(const std::vector<juce::AudioBuffer<float>>& stems,
                                                       int startSample, int position, int numSamples)>;

    /** True if separateFrom() really does the part from `firstSample` first. Any thread. */
    virtual bool canSeparateFrom() const { return false; }

    /** separateStream() that separates from `firstSample` to the end first and then wraps round to
        the start ("instant stems" from the playhead), writing each stretch where it belongs. The
        results are identical to separateStream()'s. This default runs in order through
        separateStream() (canSeparateFrom() is false); a separator that can start anywhere
        overrides both. Worker thread. */
    virtual juce::Result separateFrom(int length, int firstSample, const MixRangeReader& readMix,
                                      const StemRangeWriter& writeStems, const std::atomic<bool>* cancel,
                                      const Progress& progress)
    {
        juce::ignoreUnused(firstSample);
        if (!readMix || !writeStems)
            return juce::Result::fail("The separation was set up wrongly.");
        int readPosition = 0, writePosition = 0;
        return separateStream(
            length,
            [&readMix, &readPosition](juce::AudioBuffer<float>& dest, int destStart, int numSamples)
            {
                const auto from = readPosition;
                readPosition += numSamples;
                return readMix(dest, destStart, from, numSamples);
            },
            [&writeStems, &writePosition](const std::vector<juce::AudioBuffer<float>>& stems, int startSample,
                                          int numSamples)
            {
                const auto at = writePosition;
                writePosition += numSamples;
                return writeStems(stems, startSample, at, numSamples);
            },
            cancel, progress);
    }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Separator)
};

} // namespace gedit::ai
