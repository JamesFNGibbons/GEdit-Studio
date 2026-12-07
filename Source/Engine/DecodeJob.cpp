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

#include "Engine/DecodeJob.h"

#include "IO/AudioDecoder.h"

namespace gedit::engine
{

DecodeJob::DecodeJob(io::AudioFormats& f, juce::File fileToDecode, double rate, const DecodedSource& alreadyDecoded)
    : Job("Loading " + fileToDecode.getFileName()),
      formats(f),
      file(std::move(fileToDecode)),
      targetSampleRate(rate),
      result(std::make_shared<DecodedSource>(alreadyDecoded))
{
}

juce::Result DecodeJob::run(core::JobContext& context)
{
    if (result->audio != nullptr)
    {
        context.setProgress(1.0);
        return juce::Result::ok();
    }
    if (context.isCancelled())
        return cancelledResult();

    io::DecodedAudio decoded;
    if (const auto outcome = io::AudioDecoder(formats).decode(file, targetSampleRate, decoded, &context.getCancelFlag(),
                                                              [&context](double p) { context.setProgress(p); });
        outcome.failed())
        return context.isCancelled() ? cancelledResult() : outcome;
    if (decoded.lengthSeconds <= 0.0 || decoded.buffer.getNumSamples() == 0)
        return juce::Result::fail("\"" + file.getFileName() + "\" contains no audio.");

    auto audio = std::make_shared<SourceAudio>();
    audio->buffer = std::move(decoded.buffer);
    audio->sampleRate = decoded.sampleRate;
    result->audio = std::move(audio);
    result->lengthSeconds = decoded.lengthSeconds;
    result->soundStartSeconds = decoded.soundStartSeconds;
    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
