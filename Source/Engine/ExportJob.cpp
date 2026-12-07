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

#include "ExportJob.h"

#include "Core/TimeFormat.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioFileWriter.h"

#include <cmath>

namespace gedit::engine
{

namespace
{
constexpr double decodeShare = 0.3;  // progress at the end of decoding
constexpr double renderShare = 0.9;  // progress at the end of rendering
constexpr float silenceDb = -100.0f; // what a silent peak is reported as

/** "1,234,567" */
juce::String withThousands(juce::int64 value)
{
    auto digits = juce::String(value);
    for (int i = digits.length() - 3; i > (value < 0 ? 1 : 0); i -= 3)
        digits = digits.substring(0, i) + "," + digits.substring(i);
    return digits;
}

float toDb(float gain) { return juce::Decibels::gainToDecibels(gain, silenceDb); }

juce::String formatDb(float db, int decimals = 1)
{
    return (db > 0.0f ? "+" : "") + juce::String(db, decimals) + " dB";
}
} // namespace

// =============================================================================================
juce::String ExportReport::getSummary() const
{
    juce::StringArray lines;
    const auto kHz = sampleRate / 1000.0;
    const auto rate = juce::String(kHz, juce::approximatelyEqual(kHz, std::round(kHz)) ? 0 : 1);
    const auto depth = bitDepth == 32 ? juce::String("32-bit float") : juce::String(bitDepth) + "-bit";
    lines.add("Exported " + core::timeformat::formatMinSec(getLengthSeconds(), core::timeformat::Precision::tenths) +
              " to " + file.getFileName() + " (" + io::AudioExportSettings::getFormatName(format) + ", " + depth +
              ", " + rate + " kHz).");

    if (renderPeakDb <= silenceDb)
        lines.add("The exported range is silent.");
    else if (!juce::approximatelyEqual(normaliseGainDb, 0.0f))
        lines.add("Normalised by " + formatDb(normaliseGainDb) + ": peak " + formatDb(outputPeakDb) + "FS.");
    else
        lines.add("Peak level: " + formatDb(outputPeakDb) + "FS.");

    if (wasClipped())
        lines.add("Warning: " + withThousands(samplesOverFullScale) +
                  " samples were above 0 dBFS and have been clipped. Turn on Normalise, lower the clip "
                  "gains, or export as 32-bit float WAV.");
    else if (samplesOverFullScale > 0)
        lines.add("Note: the peak is above 0 dBFS. 32-bit float keeps it intact, but it will clip if "
                  "converted to a fixed bit depth.");

    return lines.joinIntoString("\n");
}

// =============================================================================================
ExportJob::ExportJob(io::AudioFormats& f, ExportRequest r)
    : core::Job("Export Audio"),
      formats(f),
      request(std::move(r))
{
}

juce::Result ExportJob::run(core::JobContext& context)
{
    // --- check everything cheap first ---------------------------------------------------------
    if (request.snapshot == nullptr || request.sourceFile == juce::File())
        return juce::Result::fail("There is no track to export. Load a track first.");
    if (request.target == juce::File())
        return juce::Result::fail("Choose a file to export to.");
    if (auto valid = request.settings.validate(); valid.failed())
        return valid;
    if (request.range.isEmpty() && request.tailSeconds <= 0.0)
        return juce::Result::fail("There is nothing to export: the range is empty.");

    // --- 1. decode the source at the export rate ----------------------------------------------
    context.setStatus("Reading the source track...");
    context.setProgress(0.0);

    io::DecodedAudio decoded;
    const io::AudioDecoder decoder(formats);
    if (auto r = decoder.decode(request.sourceFile, request.settings.sampleRate, decoded, &context.getCancelFlag());
        r.failed())
        return context.isCancelled() ? cancelledResult() : r;
    if (context.isCancelled())
        return cancelledResult();
    context.setProgress(decodeShare);

    SourceAudio source;
    source.buffer = std::move(decoded.buffer);
    source.sampleRate = decoded.sampleRate;

    // --- 2. render ------------------------------------------------------------------------------
    context.setStatus("Rendering...");
    OfflineRenderer::Settings renderSettings;
    renderSettings.range = request.range;
    renderSettings.tailSeconds = request.tailSeconds;
    renderSettings.sampleRate = source.sampleRate;

    juce::AudioBuffer<float> rendered;
    if (auto r = OfflineRenderer::render(*request.snapshot, &source, renderSettings, rendered, &context.getCancelFlag(),
                                         [&context](double p)
                                         { context.setProgress(decodeShare + p * (renderShare - decodeShare)); });
        r.failed())
        return r;

    source.buffer.setSize(0, 0); // free the decoded track before writing

    // --- 3. levels ------------------------------------------------------------------------------
    report->file = request.target;
    report->format = request.settings.format;
    report->bitDepth = request.settings.bitDepth;
    report->sampleRate = renderSettings.sampleRate;
    report->lengthInSamples = rendered.getNumSamples();
    report->renderPeakDb = toDb(OfflineRenderer::getPeak(rendered));

    if (request.normalise)
        report->normaliseGainDb = toDb(OfflineRenderer::normaliseToPeak(rendered, request.normaliseCeilingDb));

    report->outputPeakDb = toDb(OfflineRenderer::getPeak(rendered));
    report->samplesOverFullScale = OfflineRenderer::countClippedSamples(rendered);

    if (context.isCancelled())
        return cancelledResult();

    // --- 4. write -------------------------------------------------------------------------------
    context.setStatus("Writing " + request.target.getFileName() + "...");
    context.setProgress(renderShare);

    auto writeSettings = request.settings;
    writeSettings.sampleRate = 0.0; // already rendered at the export rate: no resampling
    const io::AudioFileWriter writer(formats);
    if (auto r = writer.write(rendered, renderSettings.sampleRate, writeSettings, request.target); r.failed())
        return r;

    report->written = true;
    context.setStatus("Done");
    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
