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

namespace gedit::engine
{

AnalysisJob::AnalysisJob(io::AudioFormats& f, juce::File fileToAnalyse, dsp::analysis::AnalysisOptions o)
    : Job("Analysing " + fileToAnalyse.getFileName()),
      formats(f),
      file(std::move(fileToAnalyse)),
      options(o)
{
}

juce::Result AnalysisJob::run(core::JobContext& context)
{
    context.setStatus("Reading");
    io::DecodedAudio audio;
    if (const auto decoded = io::AudioDecoder(formats).decode(file, 0.0, audio, &context.getCancelFlag());
        decoded.failed())
        return context.isCancelled() ? cancelledResult() : decoded;
    context.setProgress(0.4);

    context.setStatus("Detecting tempo and key");
    dsp::analysis::TrackAnalysis analysis;
    if (const auto analysed =
            dsp::analysis::analyseTrack(audio.buffer, audio.sampleRate, options, analysis, &context.getCancelFlag());
        analysed.failed())
        return context.isCancelled() ? cancelledResult() : analysed;

    *result = std::move(analysis);
    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
