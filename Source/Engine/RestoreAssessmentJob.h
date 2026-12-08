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
#include "DSP/Restoration/Restoration.h"
#include "Engine/RestoreProcessing.h"

#include <juce_core/juce_core.h>

#include <functional>

namespace gedit::engine
{

/** How an assessment ended. On failure (or cancellation, core::Job::isCancelledResult()) `report` is
    empty. */
struct RestoreAssessmentResult
{
    juce::Result result = juce::Result::ok();
    juce::File audioFile;
    dsp::QualityReport report{};
};

/** Which assessor runs. The default is the app's; tests replace it. */
struct RestoreAssessmentOptions
{
    /** Assesses a source read through `read` (`totalSamples` samples, `numChannels` channels at
        `sampleRate`), telling `keepGoing` its progress. Worker thread. */
    using Assessor =
        std::function<dsp::QualityReport(const RestoreRead& read, juce::int64 totalSamples, int numChannels,
                                         double sampleRate, const RestoreKeepGoing& keepGoing)>;

    Assessor assess; // empty: dsp::QualityAssessor::assess
};

/** Background job: streams an audio file through dsp::QualityAssessor (clicks, crackle, hiss, hum,
    clipping, bandwidth...) and returns its dsp::QualityReport for the Restore view.

    The file is read block by block (io::AudioStreamReader, two channels at its own rate), never held
    whole. Add it to the app's core::JobQueue; progress and cancel go through its JobContext.
    `onFinished` is called exactly once, on the message thread, when run() ends (also on failure and
    cancellation). */
class RestoreAssessmentJob final : public core::Job
{
public:
    /** Any thread. */
    RestoreAssessmentJob(juce::File audioFile, std::function<void(RestoreAssessmentResult)> onFinished,
                         RestoreAssessmentOptions options = {});

    /** Does the work and posts the result to the message thread. Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The work of run(), returning the result instead of posting it. Worker thread. */
    static RestoreAssessmentResult assess(const juce::File& audioFile, const RestoreAssessmentOptions& options,
                                          core::JobContext& context);

private:
    juce::File audioFile;
    std::function<void(RestoreAssessmentResult)> onFinished;
    RestoreAssessmentOptions options;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestoreAssessmentJob)
};

} // namespace gedit::engine
