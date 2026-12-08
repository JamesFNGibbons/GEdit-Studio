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

#include "Engine/Mastering/MasterPreviewJob.h"

#include "DSP/Mastering/LoudnessMeter.h"
#include "Engine/DeviceChain.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "Engine/OfflineRenderer.h"

#include <cmath>

namespace gedit::engine
{

namespace
{
constexpr int progressInterval = 64;    // blocks between progress reports
constexpr int partialCheckInterval = 8; // blocks between looks at the clock for a partial preview

/** Streams one version of the mix into its peaks, bands and loudness meter. */
struct VersionBuilder
{
    WaveformPeaksBuilder peaks;
    dsp::analysis::BandWaveformAnalyser bands;
    dsp::LoudnessMeter meter;

    void prepare(double rate, juce::int64 expected)
    {
        peaks.prepare(rate, expected);
        bands.prepare(rate, static_cast<double>(MasterPreviewJob::bandBinSamples) / rate, expected);
        meter.prepare(rate, MasterPreviewJob::blockSize, 2);
    }

    /** Adds `count` samples of `buffer` from `offset`. */
    void add(juce::AudioBuffer<float>& buffer, int offset, int count, float reductionDb)
    {
        if (count <= 0)
            return;
        const auto* left = buffer.getReadPointer(0, offset);
        const auto* right = buffer.getReadPointer(1, offset);
        peaks.process(left, right, count, reductionDb);
        bands.process(left, right, count);
        juce::AudioBuffer<float> view(buffer.getArrayOfWritePointers(), 2, offset, count);
        meter.process(view, count);
    }

    /** Everything so far, as a partial version (no loudness reading yet). */
    std::shared_ptr<const MasterPreviewVersion> snapshot() const
    {
        auto version = std::make_shared<MasterPreviewVersion>();
        version->peaks = peaks.snapshot();
        version->bands = bands.getBinsSoFar();
        return version;
    }

    std::shared_ptr<const MasterPreviewVersion> finish()
    {
        auto version = std::make_shared<MasterPreviewVersion>();
        version->peaks = peaks.finish();
        version->bands = bands.finish();
        const auto reading = meter.getReading();
        version->integratedLufs = reading.integratedLufs;
        version->truePeakDb = reading.truePeakDb;
        return version;
    }
};

double renderRate(const MasterPreviewRequest& request) noexcept
{
    if (request.sampleRate > 0.0)
        return request.sampleRate;
    for (const auto& audio : request.audio)
        if (audio != nullptr && audio->sampleRate > 0.0)
            return audio->sampleRate;
    return 44100.0;
}
} // namespace

// --- results ----------------------------------------------------------------------------------
float MasterPreviewVersion::getPlrDb() const noexcept
{
    if (!(integratedLufs > -70.0f) || !(truePeakDb > -100.0f))
        return 0.0f;
    return truePeakDb - integratedLufs;
}

OverCompression OverCompression::assess(float plrDb, double reductionShare)
{
    OverCompression o;
    o.plrDb = plrDb;
    o.reductionShare = reductionShare;
    const bool lowPlr = plrDb > 0.0f && plrDb < plrWarningDb;
    const bool heavyReduction = reductionShare > heavyReductionShare;
    o.warn = lowPlr || heavyReduction;
    if (!o.warn)
        return o;

    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    o.text = "Heavily limited";
    if (lowPlr)
        o.text << dot << "PLR " << juce::String(juce::roundToInt(plrDb)) << " dB";
    if (heavyReduction)
        o.text << dot << juce::String(juce::roundToInt(reductionShare * 100.0)) << "% over "
               << juce::String(juce::roundToInt(heavyReductionDb)) << " dB GR";
    return o;
}

OverCompression MasterPreview::assess() const
{
    if (mastered == nullptr || mastered->peaks.isEmpty())
        return {};
    return OverCompression::assess(mastered->getPlrDb(),
                                   mastered->peaks.getShareWithReductionOver(OverCompression::heavyReductionDb));
}

// --- the job ----------------------------------------------------------------------------------
MasterPreviewJob::MasterPreviewJob(MasterPreviewRequest r) : core::Job("Master Preview"), request(std::move(r)) {}

juce::Result MasterPreviewJob::run(core::JobContext& context)
{
    auto partialFeed = feed;
    return render(
        request, *result, &context.getCancelFlag(), [&context](double p) { context.setProgress(p); },
        dsp::EffectRegistry::instance(),
        [partialFeed](std::shared_ptr<const MasterPreview> partial) { partialFeed->post(std::move(partial)); });
}

std::optional<float> MasterPreviewJob::findCeilingDb(const model::EffectChainState& chain,
                                                     const dsp::EffectRegistry& registry)
{
    std::optional<float> ceiling;
    for (const auto& slot : chain.slots)
    {
        if (!slot.enabled || slot.typeId != mastering::limiterId)
            continue;
        auto effect = registry.create(slot.typeId);
        if (effect == nullptr)
            continue;
        if (slot.state.isValid())
            (void)effect->setState(slot.state);
        if (const auto* parameter = mastering::find(*effect, mastering::Role::limiterCeiling))
            ceiling = parameter->getValue();
    }
    return ceiling;
}

juce::Result MasterPreviewJob::render(const MasterPreviewRequest& job, MasterPreview& out,
                                      const std::atomic<bool>* cancel, const std::function<void(double)>& progress,
                                      const dsp::EffectRegistry& registry, const PartialCallback& partial)
{
    out = {};
    out.complete = true;
    out.snapshot = job.snapshot;
    out.sampleRate = renderRate(job);
    if (job.snapshot == nullptr || job.snapshot->secondsPerBeat <= 0.0)
        return juce::Result::ok();

    const auto& snapshot = *job.snapshot;
    const auto rate = out.sampleRate;
    OfflineRenderer::Settings settings;
    settings.range = OfflineRenderer::getArrangementRange(snapshot);
    settings.sampleRate = rate;
    if (settings.range.isEmpty())
        return juce::Result::ok();
    if (settings.range.length() * snapshot.secondsPerBeat > OfflineRenderer::maxLengthSeconds)
        return juce::Result::fail("The arrangement is too long for the master preview.");
    const auto total = OfflineRenderer::getLengthInSamples(snapshot, settings);
    if (total <= 0)
        return juce::Result::ok();
    out.totalSamples = total;

    // Straight through, as an export plays: the loop brace is for playback only.
    auto straight = snapshot;
    straight.loop.enabled = false;

    std::vector<const SourceAudio*> sources;
    sources.reserve(job.audio.size());
    for (const auto& audio : job.audio)
        sources.push_back(audio.get());

    RenderScratch scratch;
    scratch.prepare(blockSize, static_cast<int>(snapshot.tracks.size()),
                    StretchSettings::forOfflineRender(snapshot, rate));

    // Fresh devices, built from the snapshot exactly as the engine builds them.
    std::vector<std::unique_ptr<DeviceChain>> chainOwners;
    std::vector<DeviceChain*> trackChains(snapshot.tracks.size(), nullptr);
    for (size_t i = 0; i < snapshot.tracks.size(); ++i)
    {
        if (snapshot.tracks[i].devices.isEmpty())
            continue;
        chainOwners.push_back(std::make_unique<DeviceChain>(snapshot.tracks[i].devices, rate, blockSize, registry));
        trackChains[i] = chainOwners.back().get();
    }

    // The master chain always runs here (the A/B switch only decides what playback plays).
    std::unique_ptr<DeviceChain> master;
    if (!snapshot.masterDevices.isEmpty())
    {
        master = std::make_unique<DeviceChain>(snapshot.masterDevices, rate, blockSize, registry);
        if (master->isEmpty())
            master.reset();
    }
    out.hasChain = master != nullptr;
    if (master != nullptr)
        out.ceilingDb = findCeilingDb(snapshot.masterDevices, registry);
    const auto latency = master != nullptr ? juce::jmax(0, master->getLatencySamples()) : 0;

    // The mix before the master chain, as it reaches the chain in playback (after the master volume).
    ArrangementRenderer::Options options{rate, false};
    options.trackChains = trackChains;
    options.master = nullptr;

    VersionBuilder original, mastered;
    original.prepare(rate, total);
    if (master != nullptr)
        mastered.prepare(rate, total);

    juce::AudioBuffer<float> dry(2, blockSize), wet(2, blockSize);
    auto position = settings.range.start;
    auto toSkip = static_cast<juce::int64>(latency); // the chain's first output is its latency
    juce::int64 masteredDone = 0;
    const auto renderTotal = total + (master != nullptr ? latency : 0);
    int blocks = 0;

    // A partial preview of everything rendered so far, every partialIntervalMs.
    const auto postPartial = [&]
    {
        auto p = std::make_shared<MasterPreview>();
        p->snapshot = out.snapshot;
        p->sampleRate = rate;
        p->hasChain = out.hasChain;
        p->ceilingDb = out.ceilingDb;
        p->totalSamples = total;
        p->complete = false;
        p->original = original.snapshot();
        p->mastered = master != nullptr ? mastered.snapshot() : p->original;
        p->renderedSamples =
            juce::jmin(p->original->peaks.getLengthInSamples(), p->mastered->peaks.getLengthInSamples());
        partial(std::move(p));
    };
    auto lastPartialMs = juce::Time::getMillisecondCounterHiRes();
    if (partial)
        postPartial(); // nothing rendered yet: the length, so the view can lay out

    for (juce::int64 done = 0; done < renderTotal;)
    {
        if (cancel != nullptr && cancel->load())
            return core::Job::cancelledResult();

        auto n = static_cast<int>(juce::jmin<juce::int64>(blockSize, renderTotal - done));
        dry.clear();
        if (done < total)
        {
            n = static_cast<int>(juce::jmin<juce::int64>(n, total - done));
            position = ArrangementRenderer::render(straight, sources, scratch, dry, 0, n, position, options);
            original.add(dry, 0, n, 0.0f);
        }
        // Past the end: silence through the chain flushes what its latency holds back.

        if (master != nullptr)
        {
            for (int ch = 0; ch < 2; ++ch)
                wet.copyFrom(ch, 0, dry, ch, 0, n);
            master->process(wet, 0, n);
            const auto reduction = master->getGainReductionDb();

            const auto skip = static_cast<int>(juce::jmin<juce::int64>(toSkip, n));
            toSkip -= skip;
            const auto count = static_cast<int>(juce::jmin<juce::int64>(n - skip, total - masteredDone));
            mastered.add(wet, skip, count, reduction);
            masteredDone += juce::jmax(0, count);
        }

        done += n;
        ++blocks;
        if (progress && (blocks % progressInterval == 0 || done == renderTotal))
            progress(static_cast<double>(done) / static_cast<double>(renderTotal));
        if (partial && blocks % partialCheckInterval == 0 && done < renderTotal)
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (now - lastPartialMs >= partialIntervalMs)
            {
                lastPartialMs = now;
                postPartial();
            }
        }
    }

    out.original = original.finish();
    out.mastered = master != nullptr ? mastered.finish() : out.original;
    out.renderedSamples = total;
    return juce::Result::ok();
}

} // namespace gedit::engine
