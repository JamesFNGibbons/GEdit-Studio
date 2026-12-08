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

#include "Engine/RestoreJob.h"

#include "IO/AppSettings.h"
#include "IO/AudioFormats.h"
#include "IO/AudioStreamReader.h"
#include "IO/AudioStreamWriter.h"
#include "IO/ContentHash.h"

#include <juce_events/juce_events.h>

#include <algorithm>

namespace gedit::engine
{

namespace
{
constexpr int silenceBlock = 8192;
} // namespace

RestoreJob::RestoreJob(RestoreRequest r, std::function<void(RestoreResult)> finished, RestoreOptions o)
    : Job("Restoring " + r.audioFile.getFileName()),
      request(std::move(r)),
      onFinished(std::move(finished)),
      options(std::move(o))
{
}

juce::File RestoreJob::getDefaultCacheFolder()
{
    return io::AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory().getChildFile(
        "GEdit Studio Restored");
}

juce::String RestoreJob::getCacheKey(const io::ContentHash& hash, const juce::ValueTree& settings,
                                     const juce::String& processorId)
{
    // The settings as one line of XML: the same tree always gives the same text.
    const auto text = "restore-v" + juce::String(cacheVersion) + "|" + processorId + "|" +
                      settings.toXmlString(juce::XmlElement::TextFormat().singleLine().withoutHeader());
    const auto utf8 = text.toUTF8();
    const auto digest = io::ContentHash::ofData(utf8.getAddress(), utf8.sizeInBytes()).toString();
    return hash.toString() + "-" + digest.substring(0, 16);
}

juce::Result RestoreJob::run(core::JobContext& context)
{
    auto result = restore(request, options, context);
    const auto status = result.result;
    if (onFinished)
        juce::MessageManager::callAsync([callback = onFinished, finished = std::move(result)] { callback(finished); });
    return status;
}

RestoreResult RestoreJob::restore(const RestoreRequest& request, const RestoreOptions& options,
                                  core::JobContext& context)
{
    const auto fail = [&context](const juce::Result& r)
    {
        RestoreResult failed;
        failed.result = context.isCancelled() ? cancelledResult() : r;
        return failed;
    };

    const auto name = request.audioFile.getFileName();
    context.setStatus("Checking for a restored copy of " + name);
    const auto hash = io::ContentHash::ofFile(request.audioFile);
    if (!hash.has_value())
        return fail(juce::Result::fail("Couldn't read " + request.audioFile.getFullPathName() + "."));

    RestoreResult result;
    result.settings = options.settingsTree.isValid() ? options.settingsTree : request.settings.toValueTree();
    const auto root = options.cacheFolder == juce::File() ? getDefaultCacheFolder() : options.cacheFolder;
    result.file = root.getChildFile(getCacheKey(*hash, result.settings, options.processorId) + ".wav");

    io::AudioFormats formats;
    if (result.file.existsAsFile())
    {
        // Reuse it if it still opens with the source's length.
        io::AudioStreamReader cached(formats), source(formats);
        if (cached.open(result.file).wasOk() && source.open(request.audioFile).wasOk() &&
            cached.getLength() == source.getLength() && cached.getSampleRate() > 0.0)
        {
            result.lengthSeconds = static_cast<double>(cached.getLength()) / cached.getSampleRate();
            result.fromCache = true;
            context.setProgress(1.0);
            return result;
        }
    }

    io::AudioStreamReader source(formats);
    if (const auto opened = source.open(request.audioFile); opened.failed())
        return fail(opened);
    const auto rate = source.getSampleRate();
    const auto total = static_cast<juce::int64>(source.getLength());

    io::AudioStreamWriter writer(formats);
    if (const auto opened = writer.open(result.file, rate, 2); opened.failed())
        return fail(opened);

    auto processor = RestoreProcessing::create(options.makeProcessor, request.settings, rate, 2);
    if (processor == nullptr)
        return fail(juce::Result::fail("The restoration couldn't start."));

    // The restored audio arrives in order; anything before what is written already is dropped and a
    // gap is filled with silence, so the file always lines up with the source sample for sample.
    juce::AudioBuffer<float> silence;
    juce::int64 written = 0;
    const auto writeSilence = [&](juce::int64 upTo)
    {
        while (written < upTo)
        {
            if (silence.getNumSamples() == 0)
            {
                silence.setSize(2, silenceBlock);
                silence.clear();
            }
            const auto count = static_cast<int>(std::min(static_cast<juce::int64>(silenceBlock), upTo - written));
            if (const auto done = writer.write(silence, 0, count); done.failed())
                return done;
            written += count;
        }
        return juce::Result::ok();
    };
    const RestoreWrite write = [&](const juce::AudioBuffer<float>& buffer, juce::int64 start, int numSamples)
    {
        if (buffer.getNumChannels() < 2 || numSamples < 0 || numSamples > buffer.getNumSamples())
            return juce::Result::fail("The restoration returned audio of the wrong size.");
        const auto end = std::min(start + numSamples, total);
        if (const auto gap = writeSilence(std::min(start, total)); gap.failed())
            return gap;
        if (end <= written)
            return juce::Result::ok();
        const auto skip = static_cast<int>(written - start);
        const auto count = static_cast<int>(end - written);
        if (const auto done = writer.write(buffer, skip, count); done.failed())
            return done;
        written += count;
        return juce::Result::ok();
    };

    const juce::String dot(juce::CharPointer_UTF8(" \xc2\xb7 ")); // " · "
    double lastShown = -1.0;
    const RestoreKeepGoing keepGoing = [&](float progress)
    {
        const auto p = juce::jlimit(0.0, 1.0, static_cast<double>(progress));
        context.setProgress(0.02 + 0.96 * p);
        if (p - lastShown >= 0.01)
        {
            lastShown = p;
            context.setStatus("Restoring " + name + dot + juce::String(juce::roundToInt(p * 100.0)) + "%");
        }
        return !context.isCancelled();
    };

    context.setStatus("Restoring " + name);
    context.setProgress(0.02);
    const auto processed = processor->process(RestoreProcessing::makeRead(source), write, total, keepGoing);
    processor.reset();
    if (context.isCancelled())
        return fail(cancelledResult());
    if (processed.failed())
        return fail(processed);

    context.setStatus("Writing the restored file");
    if (const auto padded = writeSilence(total); padded.failed())
        return fail(padded);
    if (const auto committed = writer.commit(); committed.failed())
        return fail(committed);

    result.lengthSeconds = rate > 0.0 ? static_cast<double>(total) / rate : 0.0;
    context.setProgress(1.0);
    return result;
}

} // namespace gedit::engine
