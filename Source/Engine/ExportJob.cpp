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

#include "ExportJob.h"

#include "Core/TimeFormat.h"
#include "Engine/Mastering/LoudnessNormalisation.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioFileWriter.h"

#include <cmath>
#include <memory>
#include <vector>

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
    lines.add("Exported " + core::timeformat::formatMinSec(getLengthSeconds(), core::timeformat::Precision::tenths) +
              " to " + file.getFileName() + " (" + io::AudioExportSettings::getFormatName(format) + ", " + quality +
              ", " + rate + " kHz).");

    if (renderPeakDb <= silenceDb)
        lines.add("The exported range is silent.");
    else if (loudnessNormalised)
        lines.add("Loudness-normalised from " + juce::String(measuredLufs, 1) + " to " + juce::String(outputLufs, 1) +
                  " LUFS, true peak " + juce::String(outputTruePeakDb, 1) + " dBTP" + (limited ? " (limited)." : ".") +
                  (limiterMissing ? " No limiter is available, so it was turned down to keep the peak under the "
                                    "ceiling."
                                  : ""));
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
    if (request.snapshot == nullptr || request.snapshot->sources.empty())
        return juce::Result::fail("There is no track to export. Load a track first.");
    if (request.target == juce::File())
        return juce::Result::fail("Choose a file to export to.");
    if (auto valid = request.settings.validate(); valid.failed())
        return valid;
    if (request.range.isEmpty() && request.tailSeconds <= 0.0)
        return juce::Result::fail("There is nothing to export: the range is empty.");

    // --- 1. decode the sources at the export rate ---------------------------------------------
    context.setProgress(0.0);

    const auto& refs = request.snapshot->sources;
    std::vector<std::shared_ptr<const SourceAudio>> decodedSources(refs.size());
    std::vector<const SourceAudio*> sources(refs.size(), nullptr);
    const io::AudioDecoder decoder(formats);
    auto rate = request.settings.sampleRate; // 0: the first file's own rate, then every file at that

    for (size_t i = 0; i < refs.size(); ++i)
    {
        // A file used by several sources is decoded once.
        for (size_t j = 0; j < i && decodedSources[i] == nullptr; ++j)
            if (refs[j].file == refs[i].file)
                decodedSources[i] = decodedSources[j];

        if (decodedSources[i] == nullptr)
        {
            context.setStatus("Reading " + refs[i].file.getFileName() + "...");
            io::DecodedAudio decoded;
            if (auto r = decoder.decode(refs[i].file, rate, decoded, &context.getCancelFlag()); r.failed())
                return context.isCancelled() ? cancelledResult() : r;
            if (context.isCancelled())
                return cancelledResult();

            auto audio = std::make_shared<SourceAudio>();
            audio->buffer = std::move(decoded.buffer);
            audio->sampleRate = decoded.sampleRate;
            rate = audio->sampleRate;
            decodedSources[i] = std::move(audio);
        }

        sources[i] = decodedSources[i].get();
        context.setProgress(decodeShare * static_cast<double>(i + 1) / static_cast<double>(refs.size()));
    }

    // --- 2. render ------------------------------------------------------------------------------
    context.setStatus("Rendering...");
    OfflineRenderer::Settings renderSettings;
    renderSettings.range = request.range;
    renderSettings.tailSeconds = request.tailSeconds;
    renderSettings.sampleRate = rate;

    juce::AudioBuffer<float> rendered;
    if (auto r = OfflineRenderer::render(*request.snapshot, sources, renderSettings, rendered, &context.getCancelFlag(),
                                         [&context](double p)
                                         { context.setProgress(decodeShare + p * (renderShare - decodeShare)); });
        r.failed())
        return r;

    // Free the decoded sources before writing.
    sources.clear();
    decodedSources.clear();

    // --- 3. levels ------------------------------------------------------------------------------
    report->file = request.target;
    report->format = request.settings.format;
    report->quality = request.settings.getQualityName();
    report->floatingPoint = request.settings.isFloatingPoint();

    // Already rendered at the export rate, except that MP3 converts rates it can't store.
    auto writeSettings = request.settings;
    writeSettings.sampleRate = 0.0;
    report->sampleRate = writeSettings.getFileSampleRate(renderSettings.sampleRate);
    report->lengthInSamples = static_cast<juce::int64>(
        std::llround(static_cast<double>(rendered.getNumSamples()) * report->sampleRate / renderSettings.sampleRate));
    report->renderPeakDb = toDb(OfflineRenderer::getPeak(rendered));

    if (request.loudnessNormalise)
    {
        // Pass 1: measure. Pass 2: gain, and the limiter only if the gain would pass the ceiling.
        context.setStatus("Measuring loudness...");
        const auto exportRate = renderSettings.sampleRate;
        const auto before = LoudnessNormalisation::measure(rendered, exportRate, &context.getCancelFlag());
        if (context.isCancelled())
            return cancelledResult();
        const auto plan = LoudnessNormalisation::plan(before.integratedLufs, before.truePeakDb, request.targetLufs,
                                                      request.truePeakCeilingDb);
        rendered.applyGain(juce::Decibels::decibelsToGain(plan.gainDb));
        if (plan.needsLimiter)
        {
            context.setStatus("Limiting...");
            report->limited = LoudnessNormalisation::limit(rendered, exportRate, request.truePeakCeilingDb);
            report->limiterMissing = !report->limited;
        }

        auto after = LoudnessNormalisation::measure(rendered, exportRate, &context.getCancelFlag());
        if (context.isCancelled())
            return cancelledResult();
        // Whatever is still over the ceiling (no limiter, or one that isn't true-peak) is trimmed.
        if (const auto trim = LoudnessNormalisation::safetyTrimDb(after.truePeakDb, request.truePeakCeilingDb);
            trim < 0.0f)
        {
            rendered.applyGain(juce::Decibels::decibelsToGain(trim));
            after.integratedLufs += trim;
            after.truePeakDb += trim;
        }

        report->loudnessNormalised = !before.isSilent();
        report->measuredLufs = before.integratedLufs;
        report->outputLufs = after.integratedLufs;
        report->outputTruePeakDb = after.truePeakDb;
        report->normaliseGainDb = report->outputLufs - report->measuredLufs;
    }
    else if (request.normalise)
        report->normaliseGainDb = toDb(OfflineRenderer::normaliseToPeak(rendered, request.normaliseCeilingDb));

    report->outputPeakDb = toDb(OfflineRenderer::getPeak(rendered));
    report->samplesOverFullScale = OfflineRenderer::countClippedSamples(rendered);

    if (context.isCancelled())
        return cancelledResult();

    // --- 4. write -------------------------------------------------------------------------------
    context.setStatus("Writing " + request.target.getFileName() + "...");
    context.setProgress(renderShare);

    const io::AudioFileWriter writer(formats);
    if (auto r =
            writer.write(rendered, renderSettings.sampleRate, writeSettings, request.target, &context.getCancelFlag(),
                         [&context](double p) { context.setProgress(renderShare + p * (1.0 - renderShare)); });
        r.failed())
        return context.isCancelled() ? cancelledResult() : r;

    report->written = true;
    context.setStatus("Done");
    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
