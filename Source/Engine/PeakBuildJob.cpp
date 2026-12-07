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

#include "Engine/PeakBuildJob.h"

#include "IO/Peaks/PeakBuilder.h"

namespace gedit::engine
{

namespace
{
/** How often (as a proportion of the file) partial peaks are published while reading. */
constexpr double partialEvery = 0.05;
/** Files shorter than this many seconds are read so quickly that a preview isn't worth it. */
constexpr double previewMinimumSeconds = 120.0;

/** Formats whose readers seek straight to any sample. */
bool seeksCheaply(const juce::AudioFormatReader& reader)
{
    return reader.getFormatName() == "WAV file" || reader.getFormatName() == "AIFF file";
}
} // namespace

PeakBuildJob::PeakBuildJob(io::AudioFormats& f, const io::PeakCache* c, juce::File fileToRead)
    : Job("Waveform of " + fileToRead.getFileName()),
      formats(f),
      cache(c),
      file(std::move(fileToRead))
{
}

juce::Result PeakBuildJob::run(core::JobContext& context)
{
    context.setStatus("Reading waveform");
    const auto hash = io::ContentHash::ofFile(file);
    if (!hash)
        return juce::Result::fail("Couldn't read " + file.getFileName() + ".");

    if (cache != nullptr)
    {
        if (auto cached = cache->load(*hash))
        {
            output->setPeaks(std::move(cached));
            output->hash = hash;
            output->fromCache = true;
            context.setProgress(1.0);
            return juce::Result::ok();
        }
    }

    if (context.isCancelled())
        return cancelledResult();

    const auto reader = formats.createReaderFor(file);
    if (reader == nullptr)
        return juce::Result::fail("Couldn't open " + file.getFileName() + " as audio.");

    if (seeksCheaply(*reader) &&
        static_cast<double>(reader->lengthInSamples) > previewMinimumSeconds * reader->sampleRate)
    {
        context.setStatus("Previewing waveform");
        io::PeakData preview;
        if (io::PeakBuilder::readPreview(*reader, preview, &context.getCancelFlag()).wasOk())
        {
            output->setPreview(std::make_shared<const io::PeakData>(std::move(preview)));
            context.setProgress(0.01);
        }
        else if (context.isCancelled())
            return cancelledResult();
        context.setStatus("Reading waveform");
    }

    io::PeakData peaks;
    const auto read = io::PeakBuilder::readAll(
        *reader, peaks, &context.getCancelFlag(),
        [&](std::shared_ptr<const io::PeakData> partial, double progress)
        {
            output->setPeaks(std::move(partial));
            context.setProgress(progress);
        },
        partialEvery);
    if (read.failed())
        return context.isCancelled() ? cancelledResult() : read;

    auto complete = std::make_shared<const io::PeakData>(std::move(peaks));
    output->setPeaks(complete);
    output->setPreview(nullptr); // superseded
    output->hash = hash;

    // A cache that can't be written (full disk, read-only folder) only costs a rebuild next time.
    if (cache != nullptr)
        cache->save(*hash, *complete);

    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
