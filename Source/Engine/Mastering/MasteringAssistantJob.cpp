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

#include "Engine/Mastering/MasteringAssistantJob.h"

#include "Engine/DeviceChain.h"
#include "Engine/Mastering/LoudnessNormalisation.h"
#include "Engine/OfflineRenderer.h"

namespace gedit::engine
{

namespace
{
constexpr double renderShare = 0.35;   // progress at the end of the render
constexpr double analysisShare = 0.55; // ... and of the analysis
} // namespace

MasteringAssistantJob::MasteringAssistantJob(MasteringRequest r) : core::Job("Analyse & Suggest"), request(std::move(r))
{
}

juce::Result MasteringAssistantJob::run(core::JobContext& context)
{
    if (request.snapshot == nullptr || request.snapshot->tracks.empty())
        return juce::Result::fail("There is nothing to master yet. Add a track first.");

    // --- 1. render what the master chain receives ------------------------------------------------
    context.setStatus("Rendering the mix...");
    std::vector<const SourceAudio*> sources;
    sources.reserve(request.audio.size());
    for (const auto& audio : request.audio)
        sources.push_back(audio.get());

    OfflineRenderer::Settings settings;
    settings.range = OfflineRenderer::getArrangementRange(*request.snapshot);
    settings.sampleRate = request.sampleRate;
    settings.masterDevices = false;

    juce::AudioBuffer<float> mix;
    if (auto r = OfflineRenderer::render(*request.snapshot, sources, settings, mix, &context.getCancelFlag(),
                                         [&context](double p) { context.setProgress(p * renderShare); });
        r.failed())
        return r;

    // --- 2. analyse -------------------------------------------------------------------------------
    context.setStatus("Analysing...");
    suggestion->analysis = dsp::MasteringAnalysis::analyse(
        mix, request.sampleRate,
        [&context](float p)
        {
            context.setProgress(renderShare + static_cast<double>(p) * (analysisShare - renderShare));
            return !context.isCancelled();
        });
    if (context.isCancelled())
        return cancelledResult();

    // --- 3. plan ----------------------------------------------------------------------------------
    suggestion->plan = MasteringAssistant::suggest(suggestion->analysis, request.style, request.target);
    suggestion->chain = MasteringAssistant::toChain(suggestion->plan);
    if (suggestion->chain.isEmpty())
        return juce::Result::fail("The mastering devices aren't available in this build.");

    // --- 4. loudness passes: render, measure, correct the limiter gain ------------------------------
    for (int pass = 1; pass <= maxPasses; ++pass)
    {
        context.setStatus("Matching the loudness (pass " + juce::String(pass) + " of " + juce::String(maxPasses) +
                          ")...");
        auto processed = mix;
        DeviceChain chain(suggestion->chain, request.sampleRate, 512);
        chain.processOffline(processed);
        if (context.isCancelled())
            return cancelledResult();

        const auto measured = LoudnessNormalisation::measure(processed, request.sampleRate, &context.getCancelFlag());
        if (context.isCancelled())
            return cancelledResult();
        suggestion->achievedLufs = measured.integratedLufs;
        suggestion->achievedTruePeakDb = measured.truePeakDb;
        suggestion->passes = pass;
        context.setProgress(analysisShare +
                            (1.0 - analysisShare) * static_cast<double>(pass) / static_cast<double>(maxPasses));

        if (MasteringAssistant::isOnTarget(measured.integratedLufs, request.target.lufs) || pass == maxPasses)
            break;

        const auto next = MasteringAssistant::nextLimiterGain(suggestion->plan.limiterGainDb, measured.integratedLufs,
                                                              request.target.lufs);
        if (juce::approximatelyEqual(next, suggestion->plan.limiterGainDb))
            break; // silence, or the gain is at its limit
        suggestion->plan.limiterGainDb = next;
        MasteringAssistant::setChainLoudnessGain(suggestion->chain, next);
    }

    suggestion->summary = MasteringAssistant::summarise(suggestion->plan, request.target, suggestion->achievedLufs,
                                                        suggestion->achievedTruePeakDb);
    suggestion->ready = true;
    context.setStatus("Done");
    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
