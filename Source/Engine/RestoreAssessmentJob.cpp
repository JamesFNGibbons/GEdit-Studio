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

#include "Engine/RestoreAssessmentJob.h"

#include "IO/AudioFormats.h"
#include "IO/AudioStreamReader.h"

#include <juce_events/juce_events.h>

namespace gedit::engine
{

RestoreAssessmentJob::RestoreAssessmentJob(juce::File file, std::function<void(RestoreAssessmentResult)> finished,
                                           RestoreAssessmentOptions o)
    : Job("Analysing " + file.getFileName()),
      audioFile(std::move(file)),
      onFinished(std::move(finished)),
      options(std::move(o))
{
}

juce::Result RestoreAssessmentJob::run(core::JobContext& context)
{
    auto result = assess(audioFile, options, context);
    const auto status = result.result;
    if (onFinished)
        juce::MessageManager::callAsync([callback = onFinished, finished = std::move(result)] { callback(finished); });
    return status;
}

RestoreAssessmentResult RestoreAssessmentJob::assess(const juce::File& audioFile,
                                                     const RestoreAssessmentOptions& options, core::JobContext& context)
{
    RestoreAssessmentResult out;
    out.audioFile = audioFile;
    const auto fail = [&context, &out](const juce::Result& r)
    {
        out.result = context.isCancelled() ? core::Job::cancelledResult() : r;
        out.report = {};
        return out;
    };

    context.setStatus("Analysing " + audioFile.getFileName());
    io::AudioFormats formats;
    io::AudioStreamReader reader(formats);
    if (const auto opened = reader.open(audioFile); opened.failed())
        return fail(opened);

    // The first read error is kept: the assessor only sees silence after it.
    auto readError = juce::Result::ok();
    const auto readSource = RestoreProcessing::makeRead(reader);
    const RestoreRead read = [&readSource, &readError](juce::AudioBuffer<float>& dest, juce::int64 start, int count)
    {
        auto r = readSource(dest, start, count);
        if (r.failed())
        {
            if (readError.wasOk())
                readError = r;
            dest.clear(0, juce::jmin(count, dest.getNumSamples()));
        }
        return r;
    };
    const RestoreKeepGoing keepGoing = [&context, &readError](float progress)
    {
        context.setProgress(static_cast<double>(progress));
        return !context.isCancelled() && readError.wasOk();
    };

    const auto total = static_cast<juce::int64>(reader.getLength());
    const auto rate = reader.getSampleRate();
    if (options.assess)
        out.report = options.assess(read, total, 2, rate, keepGoing);
    else
        out.report = dsp::QualityAssessor::assess(read, total, 2, rate, keepGoing);

    if (context.isCancelled())
        return fail(core::Job::cancelledResult());
    if (readError.failed())
        return fail(readError);

    context.setProgress(1.0);
    return out;
}

} // namespace gedit::engine
