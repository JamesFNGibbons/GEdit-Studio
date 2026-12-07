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

#include "IO/Peaks/PeakData.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <functional>
#include <memory>

namespace gedit::io
{

/** Builds a PeakData from audio fed to it in order, block by block.

    Each level-0 peak is the min/max of 128 samples; every 4 finished peaks of a level make one peak
    of the next, so all levels grow together and a partial result (snapshot()) can be drawn at any
    zoom while the rest is still being read.

    Owned and used by one thread at a time (normally a background job's worker). */
class PeakBuilder
{
public:
    /** The shape of the file the samples come from. Any thread. */
    PeakBuilder(double sampleRate, int numChannels, juce::int64 lengthSamples);

    /** Adds the next `numSamples` samples; `channels` has getData().getNumChannels() pointers.
        Samples beyond the declared length are ignored. */
    void process(const float* const* channels, int numSamples);

    /** Closes the last, partly filled peak of every level and marks the data complete (any samples
        never fed are treated as missing, i.e. the data covers what was processed). */
    void finish();

    /** The peaks so far. */
    const PeakData& getData() const noexcept { return data; }
    /** A copy of the peaks so far, to hand to another thread. */
    std::shared_ptr<const PeakData> snapshot() const { return std::make_shared<const PeakData>(data); }
    /** Moves the peaks out (use after finish()); the builder is left empty. */
    PeakData take() { return std::move(data); }

    /** Called with a snapshot every so often while readAll() runs. Worker thread. */
    using PartialCallback = std::function<void(std::shared_ptr<const PeakData>, double progress)>;

    /** Reads all of `reader` in blocks and builds its peaks, calling `onPartial` (if set) roughly
        every `partialEveryProportion` of the file. Stops early, returning a failure, if `cancel`
        becomes true or the reader fails. Calls finish() on success. Not the audio thread. */
    static juce::Result readAll(juce::AudioFormatReader& reader, PeakData& out,
                                const std::atomic<bool>* cancel = nullptr, const PartialCallback& onPartial = {},
                                double partialEveryProportion = 0.1);

    /** A quick, approximate PeakData (see PeakData::isApproximate) for drawing the whole file while
        readAll() is still going: for each peak of the coarsest level, only `windowSamples` samples at
        its start are read, so about windowSamples / 32768 of the file. Worth it only for formats that
        seek cheaply (uncompressed). Fails if `cancel` becomes true or the reader fails. Not the audio
        thread. */
    static juce::Result readPreview(juce::AudioFormatReader& reader, PeakData& out,
                                    const std::atomic<bool>* cancel = nullptr, int windowSamples = 1024);

private:
    void addPeak(int level, const std::int16_t* minMax);
    void flush(int level);

    PeakData data;
    juce::int64 processed = 0;

    // Level 0's open peak, as floats.
    std::array<float, PeakData::maxChannels> openMin{}, openMax{};
    int openCount = 0;

    // Levels 1+: their open peak (as stored values) and how many peaks of the level below it holds.
    std::array<std::array<std::int16_t, PeakData::maxChannels * 2>, PeakData::numLevels> pending{};
    std::array<int, PeakData::numLevels> pendingCount{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PeakBuilder)
};

} // namespace gedit::io
