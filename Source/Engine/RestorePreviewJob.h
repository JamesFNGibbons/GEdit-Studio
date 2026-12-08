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

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

namespace gedit::engine
{

/** What to preview: a region of a file (clamped to the file) restored with some settings. */
struct RestorePreviewRequest
{
    juce::File audioFile;
    double startSeconds = 0.0;
    double lengthSeconds = 10.0;
    dsp::RestorationSettings settings;
    bool withDifference = true; ///< also render what the restoration removes
};

/** A rendered A/B preview: the same region of the source as it is and restored (and what the
    restoration removes), sample-aligned, two channels at the source's rate. Immutable once made;
    shared with engine::RestoreAudition. */
struct RestorePreviewAudio
{
    juce::AudioBuffer<float> original, restored, difference; ///< difference is empty without one
    double sampleRate = 0.0;
    double startSeconds = 0.0; ///< where the region starts in the file
    /** The gain already applied to `restored` so it is as loud as `original` (RMS), in dB: an A/B
        that isn't fooled by loudness. */
    float levelMatchDb = 0.0f;

    int getLength() const noexcept { return original.getNumSamples(); }
    double getLengthSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double>(getLength()) / sampleRate : 0.0;
    }
};

/** How a preview ended; `audio` is null on failure or cancellation. */
struct RestorePreviewResult
{
    juce::Result result = juce::Result::ok();
    std::shared_ptr<const RestorePreviewAudio> audio;
};

/** Which processor renders the preview (tests replace it), and how much audio before the region it
    gets to settle. */
struct RestorePreviewOptions
{
    RestoreProcessing::Factory makeProcessor; // empty: dsp::RestorationProcessor
    double prerollSeconds = 1.0;
};

/** Background job: renders a short A/B preview of a restoration for the Restore view: the region
    (the selection, or 10 s around the playhead) read from the file, restored (level-matched to the
    original), and optionally the difference (RestoreProcessing::setOutputDifference). The processor
    also gets up to `prerollSeconds` before the region, so its filters have settled where the region
    starts. The result goes to engine::RestoreAudition for looping, instant A/B switching through the
    engine's preview player.

    Add it to the app's core::JobQueue. `onFinished` is called exactly once, on the message thread. */
class RestorePreviewJob final : public core::Job
{
public:
    /** Any thread. */
    RestorePreviewJob(RestorePreviewRequest request, std::function<void(RestorePreviewResult)> onFinished,
                      RestorePreviewOptions options = {});

    /** Does the work and posts the result to the message thread. Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The work of run(), returning the result instead of posting it. Worker thread. */
    static RestorePreviewResult render(const RestorePreviewRequest& request, const RestorePreviewOptions& options,
                                       core::JobContext& context);

    /** The gain (dB) that makes `audio` as loud (RMS over every channel) as `reference`, limited to
        +-12 dB; 0 when either is silent. Any thread. */
    static float getLevelMatchDb(const juce::AudioBuffer<float>& reference, const juce::AudioBuffer<float>& audio);

private:
    RestorePreviewRequest request;
    std::function<void(RestorePreviewResult)> onFinished;
    RestorePreviewOptions options;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestorePreviewJob)
};

} // namespace gedit::engine
