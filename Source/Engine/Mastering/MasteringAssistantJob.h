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

#include "Core/Jobs/Job.h"
#include "Engine/ArrangementRenderer.h"
#include "Engine/Mastering/MasteringAssistant.h"

#include <memory>
#include <vector>

namespace gedit::engine
{

/** What the mastering assistant needs, captured on the message thread: the arrangement and its decoded
    audio (AudioEngine::getPlaybackAudio, so nothing is decoded again), the style and the target. */
struct MasteringRequest
{
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    std::vector<std::shared_ptr<const SourceAudio>> audio; ///< parallel to snapshot->sources
    double sampleRate = 44100.0;                           ///< the audio's rate
    MasteringStyle style = MasteringStyle::streaming;
    MasteringTarget target;
};

/** What the assistant proposes. Filled in by the job; read it from the completion callback. */
struct MasteringSuggestion
{
    MasteringPlan plan;
    /** The proposed master chain, ready for model::Edit::setChain (one undo step). */
    model::EffectChainState chain;
    /** Plain-English lines for the user. */
    juce::StringArray summary;
    /** The analysis of the mix before the chain. */
    dsp::MasteringAnalysis::Report analysis;
    /** What the last loudness pass measured through the proposed chain. */
    float achievedLufs = -100.0f;
    float achievedTruePeakDb = -100.0f;
    int passes = 0;
    bool ready = false;
};

/** A core::Job for "Analyse & Suggest":

    1. render the whole arrangement offline with the track devices but not the master's (what the master
       chain receives),
    2. analyse it (dsp::MasteringAnalysis),
    3. plan a chain for the style and target (MasteringAssistant::suggest / toChain),
    4. up to three loudness passes: run the proposed chain over the render, measure the integrated
       loudness and true peak, and correct the limiter gain until it is within 0.3 dB of the target.

    Cancellable between steps and blocks. Created on the message thread; runs on a worker. */
class MasteringAssistantJob : public core::Job
{
public:
    static constexpr int maxPasses = 3;

    explicit MasteringAssistantJob(MasteringRequest request);

    /** Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The suggestion this job fills in. Keep the pointer before queueing the job; read it once the job
        has completed successfully. Message thread. */
    std::shared_ptr<const MasteringSuggestion> getSuggestion() const noexcept { return suggestion; }

private:
    const MasteringRequest request;
    std::shared_ptr<MasteringSuggestion> suggestion = std::make_shared<MasteringSuggestion>();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasteringAssistantJob)
};

} // namespace gedit::engine
