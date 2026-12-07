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
#include "Engine/ArrangementRenderer.h"
#include "IO/AudioFormats.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace gedit::engine
{

/** One audio file decoded into memory, ready for the engine to play: what DecodeJob produces and
    what AudioEngine caches per file. Shared between threads; never changed once made. */
struct DecodedSource
{
    /** Stereo, at the rate it was decoded at (normally the device rate). */
    std::shared_ptr<const SourceAudio> audio;
    /** Length of the file in seconds. */
    double lengthSeconds = 0.0;
    /** Where the sound starts (io::DecodedAudio::soundStartSeconds). */
    double soundStartSeconds = 0.0;
};

/** Background job: decode a whole audio file at a target rate (the engine's device rate, so it then
    plays sample for sample) without blocking the message thread.

    Create it with AudioEngine::createDecodeJob() (which fills in the rate, and the audio itself when
    the engine already has the file decoded, so the job finishes at once), run it on a
    core::JobQueue, keep getResult() before handing the job over and read it in the completion
    callback once the job has succeeded. Progress follows the decode; cancelling stops it within a
    chunk. Failures carry io::AudioDecoder's message, which names the file. */
class DecodeJob : public core::Job
{
public:
    /** `targetSampleRate` <= 0 keeps the file's own rate. `alreadyDecoded`, if it has audio, is the
        result and run() does nothing. `formats` must outlive the job. Message thread. */
    DecodeJob(io::AudioFormats& formats, juce::File file, double targetSampleRate,
              const DecodedSource& alreadyDecoded = {});

    /** Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The file being decoded. Any thread. */
    const juce::File& getFile() const noexcept { return file; }

    /** The rate the file is decoded at (<= 0: its own). Any thread. */
    double getTargetSampleRate() const noexcept { return targetSampleRate; }

    /** Filled in when run() succeeds. Read it on the message thread after completion. */
    std::shared_ptr<const DecodedSource> getResult() const noexcept { return result; }

private:
    io::AudioFormats& formats;
    juce::File file;
    double targetSampleRate;
    std::shared_ptr<DecodedSource> result;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DecodeJob)
};

} // namespace gedit::engine
