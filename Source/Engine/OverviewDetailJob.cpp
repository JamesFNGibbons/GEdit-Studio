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

#include "Engine/OverviewDetailJob.h"

#include "Engine/OfflineRenderer.h"

#include <cmath>
#include <vector>

namespace gedit::engine
{

OverviewDetailJob::OverviewDetailJob(OverviewDetailRequest r) : core::Job("Overview detail"), request(std::move(r)) {}

juce::Result OverviewDetailJob::run(core::JobContext& context)
{
    auto out = std::make_shared<OverviewDetail>();
    auto outcome = render(request, *out, &context.getCancelFlag());
    if (outcome.wasOk())
        *result = std::move(out);
    return outcome;
}

juce::Result OverviewDetailJob::render(const OverviewDetailRequest& request, OverviewDetail& out,
                                       const std::atomic<bool>* cancel)
{
    out = {};
    out.snapshot = request.mix.snapshot;
    out.sampleRate = OverviewRenderJob::getRenderRate(request.mix);
    out.coveredStartSeconds = request.startSeconds;
    out.coveredEndSeconds = request.endSeconds;
    out.audio.setSize(2, 0);
    if (request.mix.snapshot == nullptr || request.mix.snapshot->secondsPerBeat <= 0.0 ||
        request.endSeconds <= request.startSeconds)
        return juce::Result::ok();

    const auto& snapshot = *request.mix.snapshot;
    const auto rate = out.sampleRate;
    const auto arrangementEnd = snapshot.getEndSeconds();
    if (arrangementEnd <= 0.0)
        return juce::Result::ok();

    // Start a whole number of bins from timeline 0, as the whole-mix analysis does, so the bins match.
    const auto samplesPerBin = static_cast<juce::int64>(juce::jmax(1, juce::roundToInt(request.mix.binSeconds * rate)));
    const auto wantedStart = static_cast<juce::int64>(std::floor((request.startSeconds - warmUpSeconds) * rate));
    const auto start = juce::jmax<juce::int64>(0, wantedStart / samplesPerBin * samplesPerBin);
    const auto lastUseful = juce::jmin(request.endSeconds, arrangementEnd) + warmUpSeconds;
    const auto end = juce::jmin(static_cast<juce::int64>(std::ceil(lastUseful * rate)),
                                start + static_cast<juce::int64>(maxSeconds * rate));
    if (end <= start)
        return juce::Result::ok();

    std::vector<const SourceAudio*> sources;
    sources.reserve(request.mix.audio.size());
    for (const auto& audio : request.mix.audio)
        sources.push_back(audio.get());

    // The same renderer, snapshot and audio as playback and export, from the exact sample position.
    OfflineRenderer::Settings settings;
    settings.sampleRate = rate;
    settings.range = {static_cast<double>(start) / rate / snapshot.secondsPerBeat,
                      static_cast<double>(end) / rate / snapshot.secondsPerBeat};
    if (auto rendered = OfflineRenderer::render(snapshot, sources, settings, out.audio, cancel); rendered.failed())
    {
        out.audio.setSize(2, 0);
        return rendered;
    }

    // Rounding can make the render a sample longer than asked; keep exactly [start, end).
    const auto numSamples = static_cast<int>(end - start);
    out.audio.setSize(2, numSamples, true, true, false);
    out.startSample = start;

    dsp::analysis::BandWaveformAnalyser analyser;
    analyser.prepare(rate, request.mix.binSeconds, numSamples);
    analyser.process(out.audio.getReadPointer(0), out.audio.getReadPointer(1), numSamples);
    out.bands = analyser.finish();
    return juce::Result::ok();
}

} // namespace gedit::engine
