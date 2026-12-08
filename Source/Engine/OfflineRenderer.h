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

#include "Engine/ArrangementRenderer.h"
#include "Model/Edit.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <functional>
#include <optional>

namespace gedit::engine
{

/** Renders the arrangement to a buffer in one go, as fast as the CPU allows (for export).

    It drives the same ArrangementRenderer the audio callback uses, block by block and with the
    playhead carried from block to block exactly as AudioEngine does, so an export (the full
    multitrack mix, with every track's volume, pan, mute and solo) sounds identical to playback: rendered with the same block size and sample rate the result matches the real-time
    output sample for sample. The one deliberate difference is that the loop brace is ignored: an
    export plays straight through its range instead of wrapping.

    Never touches the audio device. Static only; render() may run on any thread except the audio
    thread (it allocates the output buffer), and is normally called from a core::Job.

    Also has the buffer maths an export needs afterwards: peak measurement, peak normalisation and
    counting samples that would clip in an integer file. */
class OfflineRenderer
{
public:
    /** What to render. */
    struct Settings
    {
        /** Timeline range in beats (0 = bar 1). See getArrangementRange() / getLoopRange(). */
        model::BeatRange range;
        /** Extra time rendered after the range (for effect tails), in seconds. */
        double tailSeconds = 0.0;
        /** Rate of the rendered buffer. When it equals the source audio's rate (the usual case:
            ExportJob decodes the sources at this rate, as AudioEngine does for the device rate)
            the sources are played sample for sample. */
        double sampleRate = 44100.0;
        /** Include the metronome clicks (off for exports). */
        bool metronome = false;
        /** Samples rendered per ArrangementRenderer call. 512 matches AudioEngine's minimum
            block size. It only affects rounding in the last bits of the playhead position. */
        int blockSize = 512;
        /** Run each track's devices (pre-fader), as playback does. */
        bool trackDevices = true;
        /** Run the master devices (unless the snapshot's A/B switch bypasses them), as playback does.
            Their latency is compensated exactly: the render is trimmed by it and the end flushed. Off
            renders the mix the master chain would receive (the mastering assistant analyses that). */
        bool masterDevices = true;
    };

    /** Called with the proportion done, 0..1, from the rendering thread. */
    using ProgressCallback = std::function<void(double proportion)>;

    /** Longest render accepted, in seconds (the whole render is held in memory). */
    static constexpr double maxLengthSeconds = 3.0 * 60.0 * 60.0;

    /** Default ceiling for peak normalisation, in dBFS. */
    static constexpr float defaultCeilingDb = -0.3f;

    /** Renders `settings.range` (plus the tail) of `snapshot` into `out`, which is resized to two
        channels and getLengthInSamples() samples. `sources` is indexed like snapshot.sources; a
        missing or null entry plays silence.

        Checks `cancel` (if given) between blocks and returns core::Job::cancelledResult() as soon
        as it is set. Fails with a user-readable message for an empty or over-long range or bad
        settings; `out` is then left empty. Any thread except the audio thread. */
    static juce::Result render(const ArrangementSnapshot& snapshot, SourceAudioList sources, const Settings& settings,
                               juce::AudioBuffer<float>& out, const std::atomic<bool>* cancel = nullptr,
                               const ProgressCallback& progress = {});

    /** Number of samples render() produces for these settings. Any thread. */
    static juce::int64 getLengthInSamples(const ArrangementSnapshot& snapshot, const Settings& settings) noexcept;

    /** The whole arrangement: from beat 0 to the end of the last clip on any track (empty if
        there are no clips). Any thread. */
    static model::BeatRange getArrangementRange(const ArrangementSnapshot& snapshot) noexcept;

    /** The loop brace's range if it is non-empty (whether or not looping is switched on).
        Any thread. */
    static std::optional<model::BeatRange> getLoopRange(const ArrangementSnapshot& snapshot) noexcept;

    // --- levels ---------------------------------------------------------------------------------
    /** Highest absolute sample value over all channels (linear). Any thread. */
    static float getPeak(const juce::AudioBuffer<float>& buffer) noexcept;

    /** Number of samples (over all channels) whose magnitude is above 1.0 (0 dBFS): the samples
        an integer file would clip. Any thread. */
    static juce::int64 countClippedSamples(const juce::AudioBuffer<float>& buffer) noexcept;

    /** Scales `buffer` so its peak sits at `ceilingDb` dBFS (up or down) and returns the linear
        gain applied. A silent buffer is left alone (gain 1). Any thread. */
    static float normaliseToPeak(juce::AudioBuffer<float>& buffer, float ceilingDb = defaultCeilingDb) noexcept;

private:
    OfflineRenderer() = delete;
};

} // namespace gedit::engine
