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

#include "Engine/AnalysisJob.h"

#include "IO/AudioDecoder.h"

#include <optional>

namespace gedit::engine
{

namespace
{
constexpr double decodeShare = 0.4;           // of the progress bar, on a cache miss
constexpr double minimumProgressStep = 0.005; // progress is forwarded in steps at least this big

/** Forwards a stage's own 0..1 progress to `context` as [from, to], skipping steps too small to see so
    the queue isn't flooded with updates. */
class ProgressForwarder
{
public:
    ProgressForwarder(core::JobContext& c, double fromProportion, double toProportion)
        : context(c),
          from(fromProportion),
          to(toProportion),
          last(fromProportion)
    {
    }

    void operator()(double stageProportion)
    {
        const auto overall = from + (to - from) * juce::jlimit(0.0, 1.0, stageProportion);
        if (overall - last >= minimumProgressStep)
        {
            last = overall;
            context.setProgress(overall);
        }
    }

private:
    core::JobContext& context;
    double from, to, last;
};
} // namespace

AnalysisJob::AnalysisJob(io::AudioFormats& f, const io::AnalysisCache* c, juce::File fileToAnalyse,
                         dsp::analysis::AnalysisOptions o)
    : Job("Analysing " + fileToAnalyse.getFileName()),
      formats(f),
      cache(c),
      file(std::move(fileToAnalyse)),
      options(o)
{
}

juce::Result AnalysisJob::run(core::JobContext& context)
{
    std::optional<io::ContentHash> hash;
    if (cache != nullptr)
    {
        context.setStatus("Reading");
        hash = io::ContentHash::ofFile(file);
        if (hash)
        {
            if (auto cached = cache->load(*hash, options))
            {
                *result = std::move(*cached);
                fromCache = true;
                context.setProgress(1.0);
                return juce::Result::ok();
            }
        }
        if (context.isCancelled())
            return cancelledResult();
    }

    dsp::analysis::TrackAnalysis analysis;
    if (const auto analysed = analyse(context, analysis); analysed.failed())
        return analysed;

    // A failed save only costs another analysis next time.
    if (cache != nullptr && hash)
        cache->save(*hash, analysis, options);

    *result = std::move(analysis);
    context.setProgress(1.0);
    return juce::Result::ok();
}

juce::Result AnalysisJob::analyse(core::JobContext& context, dsp::analysis::TrackAnalysis& analysis) const
{
    context.setStatus("Reading");
    io::DecodedAudio audio;
    ProgressForwarder decodeProgress(context, 0.0, decodeShare);
    if (const auto decoded =
            io::AudioDecoder(formats).decode(file, 0.0, audio, &context.getCancelFlag(),
                                             [&decodeProgress](double proportion) { decodeProgress(proportion); });
        decoded.failed())
        return context.isCancelled() ? cancelledResult() : decoded;
    context.setProgress(decodeShare);

    context.setStatus("Detecting tempo and key");
    ProgressForwarder analysisProgress(context, decodeShare, 1.0);
    if (const auto analysed = dsp::analysis::analyseTrack(
            audio.buffer, audio.sampleRate, options, analysis, &context.getCancelFlag(),
            [&analysisProgress](float proportion) { analysisProgress(static_cast<double>(proportion)); });
        analysed.failed())
        return context.isCancelled() ? cancelledResult() : analysed;
    return juce::Result::ok();
}

} // namespace gedit::engine
