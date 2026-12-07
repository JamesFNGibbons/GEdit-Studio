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
#include "Engine/OverviewRenderJob.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <memory>

namespace gedit::engine
{

/** A stretch of the timeline to render sample by sample for the overview's deep zoom. A plain value;
    any thread. */
struct OverviewDetailRequest
{
    /** The arrangement and its decoded audio, exactly as for the whole-mix render. Its binSeconds
        should be the whole-mix waveform's actual bin length, so the colours match it. */
    OverviewRequest mix;
    /** Timeline range to cover, in seconds. The render starts a little earlier (on a band-analysis
        bin boundary) and ends a little later, so the band analysis has settled inside the range. */
    double startSeconds = 0.0;
    double endSeconds = 0.0;
};

/** The rendered mix over part of the timeline, sample for sample, plus its band analysis (for the
    colours). Immutable once built; any thread. */
struct OverviewDetail
{
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    double sampleRate = 0.0;
    /** Timeline sample (at sampleRate, 0 = bar 1) of audio's first sample. */
    juce::int64 startSample = 0;
    /** Stereo: sample i is timeline sample startSample + i, exactly as an export holds it. */
    juce::AudioBuffer<float> audio;
    /** Band analysis of `audio` with the whole-mix overview's bin length; bin 0 starts at
        startSample, a whole number of bins from timeline 0, so its bins line up with the overview's. */
    dsp::analysis::BandWaveform bands;
    /** The timeline range (seconds) this was asked to cover; the warm-up either side is extra. */
    double coveredStartSeconds = 0.0, coveredEndSeconds = 0.0;

    juce::int64 getEndSample() const noexcept { return startSample + audio.getNumSamples(); }
};

/** A core::Job that renders part of the arrangement through OfflineRenderer (the same code, snapshot
    and decoded audio as OverviewRenderJob, so every sample is the one an export holds at that
    position) and keeps the samples, so the overview can draw individual waveform cycles when it is
    zoomed in further than its bins.

    Renders are short (the visible range plus a margin, at most maxSeconds), so they are quick; it is
    cancellable between OfflineRenderer blocks. Created on the message thread and handed to a
    core::JobQueue. */
class OverviewDetailJob : public core::Job
{
public:
    /** The longest range rendered; a longer request is cut to this many seconds from its start. */
    static constexpr double maxSeconds = 60.0;
    /** Rendered before the requested start (and after its end) so the band filters have settled. */
    static constexpr double warmUpSeconds = 0.1;

    /** Any thread. */
    explicit OverviewDetailJob(OverviewDetailRequest request);

    /** Renders. Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** Where run() puts its result (null until run() succeeds). Shared, so it outlives the job (a
        core::JobQueue deletes the job before its completion callback runs). Read it in the callback. */
    using ResultSlot = std::shared_ptr<std::shared_ptr<const OverviewDetail>>;
    ResultSlot getResultSlot() const { return result; }

    /** Does the work of run(): renders the requested range (plus the warm-up) at
        OverviewRenderJob::getRenderRate and analyses it. An empty arrangement or range gives an empty
        result. Returns core::Job::cancelledResult() once `cancel` is set. Any thread except the
        audio thread. */
    static juce::Result render(const OverviewDetailRequest& request, OverviewDetail& out,
                               const std::atomic<bool>* cancel = nullptr);

private:
    OverviewDetailRequest request;
    ResultSlot result = std::make_shared<std::shared_ptr<const OverviewDetail>>();
};

} // namespace gedit::engine
