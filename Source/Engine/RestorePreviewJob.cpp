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

#include "Engine/RestorePreviewJob.h"

#include "IO/AudioFormats.h"
#include "IO/AudioStreamReader.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>

namespace gedit::engine
{

namespace
{
constexpr float maxLevelMatchDb = 12.0f;

double meanSquare(const juce::AudioBuffer<float>& audio)
{
    double sum = 0.0;
    const auto n = audio.getNumSamples();
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* data = audio.getReadPointer(ch);
        for (int i = 0; i < n; ++i)
            sum += static_cast<double>(data[i]) * static_cast<double>(data[i]);
    }
    const auto count = static_cast<double>(n) * static_cast<double>(audio.getNumChannels());
    return count > 0.0 ? sum / count : 0.0;
}

/** `audio` from sample `offset`, `length` samples long. */
juce::AudioBuffer<float> crop(const juce::AudioBuffer<float>& audio, int offset, int length)
{
    juce::AudioBuffer<float> out(audio.getNumChannels(), length);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        out.copyFrom(ch, 0, audio, ch, offset, length);
    return out;
}
} // namespace

RestorePreviewJob::RestorePreviewJob(RestorePreviewRequest r, std::function<void(RestorePreviewResult)> finished,
                                     RestorePreviewOptions o)
    : Job("Previewing restoration of " + r.audioFile.getFileName()),
      request(std::move(r)),
      onFinished(std::move(finished)),
      options(std::move(o))
{
}

juce::Result RestorePreviewJob::run(core::JobContext& context)
{
    auto result = render(request, options, context);
    const auto status = result.result;
    if (onFinished)
        juce::MessageManager::callAsync([callback = onFinished, finished = std::move(result)] { callback(finished); });
    return status;
}

float RestorePreviewJob::getLevelMatchDb(const juce::AudioBuffer<float>& reference,
                                         const juce::AudioBuffer<float>& audio)
{
    const auto target = meanSquare(reference);
    const auto actual = meanSquare(audio);
    if (!(target > 1.0e-12) || !(actual > 1.0e-12))
        return 0.0f;
    const auto db = static_cast<float>(10.0 * std::log10(target / actual));
    return juce::jlimit(-maxLevelMatchDb, maxLevelMatchDb, db);
}

RestorePreviewResult RestorePreviewJob::render(const RestorePreviewRequest& request,
                                               const RestorePreviewOptions& options, core::JobContext& context)
{
    const auto fail = [&context](const juce::Result& r)
    { return RestorePreviewResult{context.isCancelled() ? cancelledResult() : r, nullptr}; };

    context.setStatus("Rendering a preview");
    io::AudioFormats formats;
    io::AudioStreamReader reader(formats);
    if (const auto opened = reader.open(request.audioFile); opened.failed())
        return fail(opened);

    const auto rate = reader.getSampleRate();
    const auto fileLength = reader.getLength();
    const auto length = juce::jlimit(1, fileLength, juce::roundToInt(request.lengthSeconds * rate));
    const auto start = juce::jlimit(0, fileLength - length, juce::roundToInt(request.startSeconds * rate));
    const auto preroll = juce::jmin(start, juce::jmax(0, juce::roundToInt(options.prerollSeconds * rate)));
    const auto readStart = start - preroll;
    const auto readLength = preroll + length;

    juce::AudioBuffer<float> input(2, readLength);
    reader.seek(readStart);
    if (const auto read = reader.read(input, 0, readLength); read.failed())
        return fail(read);
    if (context.isCancelled())
        return fail(cancelledResult());
    context.setProgress(0.1);

    auto audio = std::make_shared<RestorePreviewAudio>();
    audio->sampleRate = rate;
    audio->startSeconds = static_cast<double>(start) / rate;
    audio->original = crop(input, preroll, length);

    // The restored region.
    {
        juce::AudioBuffer<float> restored(input);
        auto processor = RestoreProcessing::create(options.makeProcessor, request.settings, rate, 2);
        if (processor == nullptr)
            return fail(juce::Result::fail("The restoration couldn't start."));
        if (const auto done = processor->processRegion(restored); done.failed())
            return fail(done);
        audio->restored = crop(restored, preroll, length);
    }
    if (context.isCancelled())
        return fail(cancelledResult());
    context.setProgress(request.withDifference ? 0.55 : 0.95);

    // What it removes.
    if (request.withDifference)
    {
        juce::AudioBuffer<float> difference(input);
        auto processor = RestoreProcessing::create(options.makeProcessor, request.settings, rate, 2);
        if (processor == nullptr)
            return fail(juce::Result::fail("The restoration couldn't start."));
        processor->setOutputDifference(true);
        if (const auto done = processor->processRegion(difference); done.failed())
            return fail(done);
        audio->difference = crop(difference, preroll, length);
        if (context.isCancelled())
            return fail(cancelledResult());
    }

    // Level-matched, so the A/B compares the sound and not the loudness.
    audio->levelMatchDb = getLevelMatchDb(audio->original, audio->restored);
    audio->restored.applyGain(juce::Decibels::decibelsToGain(audio->levelMatchDb));

    context.setProgress(1.0);
    return RestorePreviewResult{juce::Result::ok(), std::move(audio)};
}

} // namespace gedit::engine
