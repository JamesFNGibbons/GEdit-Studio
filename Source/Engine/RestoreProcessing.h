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

#include "DSP/Restoration/Restoration.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

namespace gedit::io
{
class AudioStreamReader;
}

namespace gedit::engine
{

/** Reads `numSamples` samples of the source from sample `start` into a buffer (two channels, from its
    sample 0). Samples before 0 or past the end are zeros. */
using RestoreRead = std::function<juce::Result(juce::AudioBuffer<float>&, juce::int64 start, int numSamples)>;

/** Takes `numSamples` restored samples for positions [start, start + numSamples) of the output, from
    sample 0 of the buffer. */
using RestoreWrite = std::function<juce::Result(const juce::AudioBuffer<float>&, juce::int64 start, int numSamples)>;

/** Told the progress (0..1); returns false to stop. */
using RestoreKeepGoing = std::function<bool(float progress)>;

/** The restoration a job runs: dsp::RestorationProcessor in the app, a fake in tests. The restore
    jobs only ever use it through this interface, so tests inject one (RestoreJob's and
    RestorePreviewJob's makeProcessor options) and don't depend on the DSP itself.

    Made and used on one worker thread. */
class RestoreProcessing
{
public:
    virtual ~RestoreProcessing() = default;

    /** Restores a whole source of `totalSamples` samples, streaming: reads through `read` and hands
        the restored audio, in order and aligned with the source (latency compensated), to `write`.
        `keepGoing` is told the progress and stops the work when it returns false (the result is then
        a failure). */
    virtual juce::Result process(const RestoreRead& read, const RestoreWrite& write, juce::int64 totalSamples,
                                 const RestoreKeepGoing& keepGoing) = 0;

    /** Restores `audio` in place (a short region, e.g. for an A/B preview), aligned with the input. */
    virtual juce::Result processRegion(juce::AudioBuffer<float>& audio) = 0;

    /** Output what the restoration removes (input minus output) instead of the restored audio. */
    virtual void setOutputDifference(bool difference) = 0;

    /** Makes a processor for `settings` at `sampleRate` with `numChannels` channels. */
    using Factory = std::function<std::unique_ptr<RestoreProcessing>(const dsp::RestorationSettings& settings,
                                                                     double sampleRate, int numChannels)>;

    /** `factory`'s processor, or dsp::RestorationProcessor's when `factory` is empty. Worker thread. */
    static std::unique_ptr<RestoreProcessing> create(const Factory& factory, const dsp::RestorationSettings& settings,
                                                     double sampleRate, int numChannels);

    /** A RestoreRead over an open `reader` (which must outlive it): reads anywhere, in any order
        (seeking when the position jumps), zeros outside the file. Not thread-safe. */
    static RestoreRead makeRead(io::AudioStreamReader& reader);
};

} // namespace gedit::engine
