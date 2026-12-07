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

#include "Core/Jobs/Job.h"
#include "DSP/Analysis/BandWaveform.h"
#include "Engine/ArrangementRenderer.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace gedit::engine
{

/** What an overview render needs, captured on the message thread (normally from
    AudioEngine::getPlaybackAudio) so the job never touches the live Edit. A plain value; any thread. */
struct OverviewRequest
{
    /** The arrangement to render. Null or empty: the result is an empty waveform. */
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    /** Decoded audio parallel to snapshot->sources (null entries play silence). Shared, not copied. */
    std::vector<std::shared_ptr<const SourceAudio>> audio;
    /** Target bin length; longer edits get longer bins so the waveform stays at most maxBins. */
    double binSeconds = 0.0025;
};

/** The waveform of the whole mix, from timeline 0 to the end of the last clip, and the arrangement
    it shows (for its tempo and bar length). Immutable once built; any thread. */
struct OverviewResult
{
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    dsp::analysis::BandWaveform waveform; ///< bin 0 starts at timeline 0
    double sampleRate = 0.0;              ///< the rate it was rendered at
};

/** A core::Job that renders the whole arrangement through OfflineRenderer (the same code as
    playback and export, so every track's clips, volume, pan, mute and solo and the master volume
    are included and transients sit exactly where they will in an exported file) and analyses it
    into a dsp::analysis::BandWaveform for the overview.

    The mix is rendered in short pieces straight into the analyser, so memory stays small however
    long the edit is. While it runs, the waveform so far is published a few times a second (see
    getPartialSlot), so the overview can fill in from the left instead of staying blank. It renders at the decoded audio's own rate (the device rate), so sources play
    sample for sample as they do through the speakers. Cancellable between pieces; progress 0..1.

    Created on the message thread and handed to a core::JobQueue. */
class OverviewRenderJob : public core::Job
{
public:
    /** Upper limit on the number of bins (long edits get longer bins). */
    static constexpr size_t maxBins = 2'000'000;
    /** Samples rendered per OfflineRenderer call. */
    static constexpr int chunkSamples = 1 << 16;
    /** Least time between partial results, in ms. Longer waveforms add to it (copying them costs
        more): one more ms per partialBinsPerExtraMs bins. */
    static constexpr double partialIntervalMs = 120.0;
    static constexpr double partialBinsPerExtraMs = 10000.0;

    /** Receives the waveform so far while rendering: the arrangement's snapshot and rate with the bins
        finished up to now (a prefix of the final waveform). Called on the rendering thread. */
    using PartialCallback = std::function<void(std::shared_ptr<const OverviewResult>)>;

    /** Hands the latest partial result from the job's thread to the message thread. Any thread. */
    class PartialSlot
    {
    public:
        void publish(std::shared_ptr<const OverviewResult> soFar)
        {
            const std::scoped_lock lock(mutex);
            latest = std::move(soFar);
        }
        /** The newest partial result not yet taken, or null. */
        std::shared_ptr<const OverviewResult> take()
        {
            const std::scoped_lock lock(mutex);
            return std::exchange(latest, nullptr);
        }

    private:
        std::mutex mutex;
        std::shared_ptr<const OverviewResult> latest;
    };

    /** Any thread. */
    explicit OverviewRenderJob(OverviewRequest request);

    /** Renders and analyses. Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** Where run() puts its result (null until run() succeeds). Shared, so it outlives the job: a
        core::JobQueue deletes the job before its completion callback runs, so take the slot when
        adding the job and read it in the callback. Any thread (read it after the job completes). */
    using ResultSlot = std::shared_ptr<std::shared_ptr<const OverviewResult>>;
    ResultSlot getResultSlot() const { return result; }

    /** The result once run() has succeeded, otherwise null. Any thread, after run() returns. */
    std::shared_ptr<const OverviewResult> getResult() const { return *result; }

    /** Where run() publishes partial results while it renders. Shared like the result slot: take it
        when adding the job and read it from the queue's progress callback. Any thread. */
    std::shared_ptr<PartialSlot> getPartialSlot() const { return partial; }

    /** Does the work of run(): renders `request` and fills `out`. Returns core::Job::cancelledResult()
        once `cancel` is set. `progress` (optional) gets 0..1. `onPartial` (optional) gets the waveform so
        far, at most every `minPartialIntervalMs` (plus the extra for long waveforms) and not after the
        last piece. Any thread except the audio thread. */
    static juce::Result render(const OverviewRequest& request, OverviewResult& out,
                               const std::atomic<bool>* cancel = nullptr,
                               const std::function<void(double)>& progress = {}, const PartialCallback& onPartial = {},
                               double minPartialIntervalMs = partialIntervalMs);

    /** The rate render() uses: the first decoded source's rate, or 44.1 kHz. Any thread. */
    static double getRenderRate(const OverviewRequest& request) noexcept;

private:
    OverviewRequest request;
    ResultSlot result = std::make_shared<std::shared_ptr<const OverviewResult>>();
    std::shared_ptr<PartialSlot> partial = std::make_shared<PartialSlot>();
};

} // namespace gedit::engine
