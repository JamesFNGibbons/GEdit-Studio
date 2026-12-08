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

#include "Core/Jobs/Job.h"
#include "Engine/ArrangementRenderer.h"
#include "Engine/OfflineRenderer.h"
#include "IO/AudioExportSettings.h"
#include "Model/Edit.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace gedit::io
{
class AudioFormats;
}

namespace gedit::engine
{

/** Everything an export needs, captured on the message thread when the export starts so the job
    never touches the live Edit. A plain value type; any thread. */
struct ExportRequest
{
    /** The arrangement to render (e.g. ArrangementSnapshot::fromEdit(edit)). Required. Every source
        it lists (snapshot->sources) is decoded by the job at the export rate. */
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    /** Unused: the sources come from the snapshot. Kept so existing callers still compile; it will
        be removed once they stop setting it. */
    juce::File sourceFile;
    /** Timeline range in beats (see OfflineRenderer::getArrangementRange() / getLoopRange()). */
    model::BeatRange range;
    /** Extra seconds rendered after the range. */
    double tailSeconds = 0.0;
    /** Format, bit depth and rate of the file. sampleRate 0 means the first source file's own rate. */
    io::AudioExportSettings settings;
    /** Scale the render so its peak sits at normaliseCeilingDb. */
    bool normalise = false;
    float normaliseCeilingDb = OfflineRenderer::defaultCeilingDb;
    /** Loudness-normalise instead: bring the render to targetLufs (integrated) with its true peak no
        higher than truePeakCeilingDb, limiting only if the gain alone would pass the ceiling (see
        LoudnessNormalisation). Takes the place of `normalise`. */
    bool loudnessNormalise = false;
    float targetLufs = -14.0f;
    float truePeakCeilingDb = -1.0f;
    /** The file to write (any existing file is replaced atomically, only on success). */
    juce::File target;
};

/** What an export produced, for the report shown afterwards. Filled in by ExportJob::run(). */
struct ExportReport
{
    juce::File file;
    io::AudioExportSettings::Format format = io::AudioExportSettings::Format::wav;
    /** The file's bit depth or bitrate, e.g. "24-bit" or "320 kbps CBR" (see
        io::AudioExportSettings::getQualityName()). */
    juce::String quality;
    /** True if the file holds 32-bit float samples, which can't clip. */
    bool floatingPoint = false;
    /** Rate of the written file. */
    double sampleRate = 0.0;
    juce::int64 lengthInSamples = 0;
    /** Peak of the render before normalisation, in dBFS (-100 for silence). */
    float renderPeakDb = -100.0f;
    /** Gain applied by normalisation, in dB (0 when off). */
    float normaliseGainDb = 0.0f;
    /** Loudness normalisation (ExportRequest::loudnessNormalise): whether it ran, the render's
        integrated loudness before it, and the loudness and true peak of what was written. */
    bool loudnessNormalised = false;
    float measuredLufs = -100.0f;
    float outputLufs = -100.0f;
    float outputTruePeakDb = -100.0f;
    /** True if the limiter had to catch peaks; limiterMissing if it was needed but this build has none
        (the level was then trimmed to the ceiling instead, so it ends up quieter than the target). */
    bool limited = false;
    bool limiterMissing = false;
    /** Peak of what was written, in dBFS (before any integer clamping). */
    float outputPeakDb = -100.0f;
    /** Samples above 0 dBFS in what was written. In an integer file these were clipped; a
        32-bit float file keeps them intact. */
    juce::int64 samplesOverFullScale = 0;
    /** True once the file has been written. */
    bool written = false;

    double getLengthSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double>(lengthInSamples) / sampleRate : 0.0;
    }
    /** True if samples were clipped when writing (integer formats and MP3). */
    bool wasClipped() const noexcept { return samplesOverFullScale > 0 && !floatingPoint; }

    /** A few lines for the user: what was written, the peak level and any clipping warning.
        Any thread. */
    juce::String getSummary() const;
};

/** A core::Job that renders the arrangement (the full multitrack mix) offline and writes it to an
    audio file:

    1. decode every source file at the export rate with io::AudioDecoder (the same decode
       AudioEngine does for the device rate, so the renderer then plays them sample for sample),
    2. render the range with OfflineRenderer,
    3. measure the peak and optionally normalise it,
    4. write it with io::AudioFileWriter (atomically; no resampling needed, as step 1 already
       produced the export rate).

    Progress: about 0-30 % decoding, 30-90 % rendering, 90-100 % writing (MP3 encoding takes the
    longest). Cancellable at every step; a cancelled write leaves no file. The report is available through
    getReport() once the job has completed successfully.

    Created on the message thread and handed to a core::JobQueue. `formats` must outlive the job. */
class ExportJob : public core::Job
{
public:
    /** Message thread. */
    ExportJob(io::AudioFormats& formats, ExportRequest request);

    /** Does the export (see the class notes). Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The report this job fills in. Keep the pointer before adding the job to a queue and read
        it from the completion callback; it isn't complete before then. Message thread. */
    std::shared_ptr<const ExportReport> getReport() const noexcept { return report; }

private:
    io::AudioFormats& formats;
    const ExportRequest request;
    std::shared_ptr<ExportReport> report = std::make_shared<ExportReport>();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportJob)
};

} // namespace gedit::engine
