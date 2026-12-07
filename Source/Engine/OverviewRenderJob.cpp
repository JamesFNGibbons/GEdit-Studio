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

#include "Engine/OverviewRenderJob.h"

#include "Engine/OfflineRenderer.h"

#include <utility>

namespace gedit::engine
{

OverviewRenderJob::OverviewRenderJob(OverviewRequest r) : core::Job("Overview"), request(std::move(r)) {}

juce::Result OverviewRenderJob::run(core::JobContext& context)
{
    auto out = std::make_shared<OverviewResult>();
    auto outcome = render(
        request, *out, &context.getCancelFlag(), [&](double p) { context.setProgress(p); },
        [this](std::shared_ptr<const OverviewResult> soFar) { partial->publish(std::move(soFar)); });
    if (outcome.wasOk())
        *result = std::move(out);
    return outcome;
}

double OverviewRenderJob::getRenderRate(const OverviewRequest& request) noexcept
{
    for (const auto& audio : request.audio)
        if (audio != nullptr && audio->sampleRate > 0.0)
            return audio->sampleRate;
    return 44100.0;
}

juce::Result OverviewRenderJob::render(const OverviewRequest& request, OverviewResult& out,
                                       const std::atomic<bool>* cancel, const std::function<void(double)>& progress,
                                       const PartialCallback& onPartial, double minPartialIntervalMs)
{
    out = {};
    out.snapshot = request.snapshot;
    out.sampleRate = getRenderRate(request);
    if (request.snapshot == nullptr || request.snapshot->secondsPerBeat <= 0.0)
        return juce::Result::ok();

    const auto& snapshot = *request.snapshot;
    const auto range = OfflineRenderer::getArrangementRange(snapshot);
    if (range.isEmpty())
        return juce::Result::ok();

    const auto lengthSeconds = range.length() * snapshot.secondsPerBeat;
    if (lengthSeconds > OfflineRenderer::maxLengthSeconds)
        return juce::Result::fail("The arrangement is too long for the overview.");

    const auto rate = out.sampleRate;
    OfflineRenderer::Settings settings;
    settings.range = range;
    settings.sampleRate = rate;
    const auto totalSamples = OfflineRenderer::getLengthInSamples(snapshot, settings);

    std::vector<const SourceAudio*> sources;
    sources.reserve(request.audio.size());
    for (const auto& audio : request.audio)
        sources.push_back(audio.get());

    dsp::analysis::BandWaveformAnalyser analyser;
    const auto binSeconds = juce::jmax(request.binSeconds, lengthSeconds / static_cast<double>(maxBins));
    analyser.prepare(rate, binSeconds, totalSamples);

    // Render piece by piece, each piece starting exactly on its sample in the timeline, so the
    // analysis sees one continuous mix without holding all of it in memory.
    juce::AudioBuffer<float> piece;
    auto lastPartialMs = juce::Time::getMillisecondCounterHiRes();
    for (juce::int64 done = 0; done < totalSamples;)
    {
        if (cancel != nullptr && cancel->load())
            return core::Job::cancelledResult();

        const auto n = static_cast<int>(juce::jmin<juce::int64>(chunkSamples, totalSamples - done));
        settings.range = {static_cast<double>(done) / rate / snapshot.secondsPerBeat,
                          static_cast<double>(done + n) / rate / snapshot.secondsPerBeat};

        if (auto rendered = OfflineRenderer::render(snapshot, sources, settings, piece, cancel); rendered.failed())
            return rendered;

        // Rounding can make a piece one sample longer; the next piece starts at that sample anyway.
        const auto usable = juce::jmin(n, piece.getNumSamples());
        analyser.process(piece.getReadPointer(0), piece.getReadPointer(1), usable);
        if (usable < n)
        {
            piece.setSize(2, n - usable, false, false, true);
            piece.clear();
            analyser.process(piece.getReadPointer(0), piece.getReadPointer(1), n - usable);
        }

        done += n;

        // The waveform so far, for the overview to show while the rest renders. Published before the
        // progress, so a progress callback finds it; not after the last piece (the result follows).
        const auto& soFar = analyser.getBinsSoFar();
        const auto nowMs = juce::Time::getMillisecondCounterHiRes();
        const auto intervalMs = minPartialIntervalMs + static_cast<double>(soFar.bins.size()) / partialBinsPerExtraMs;
        if (onPartial && done < totalSamples && nowMs - lastPartialMs >= intervalMs)
        {
            lastPartialMs = nowMs;
            auto copy = std::make_shared<OverviewResult>();
            copy->snapshot = out.snapshot;
            copy->sampleRate = out.sampleRate;
            copy->waveform = soFar;
            onPartial(std::move(copy));
        }

        if (progress)
            progress(static_cast<double>(done) / static_cast<double>(totalSamples));
    }

    out.waveform = analyser.finish();
    return juce::Result::ok();
}

} // namespace gedit::engine
