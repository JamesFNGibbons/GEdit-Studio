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

#pragma once

#include "Core/Jobs/Job.h"
#include "DSP/Analysis/BandWaveform.h"
#include "DSP/Framework/EffectRegistry.h"
#include "Engine/ArrangementRenderer.h"
#include "Engine/Mastering/WaveformPeaks.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::engine
{

/** What the Master tab's waveform preview needs, captured on the message thread (normally from
    AudioEngine::getPlaybackAudio) so the job never touches the live Edit. */
struct MasterPreviewRequest
{
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    std::vector<std::shared_ptr<const SourceAudio>> audio; ///< parallel to snapshot->sources
    double sampleRate = 0.0;                               ///< 0: the decoded audio's own rate
};

/** One version of the mix (original or mastered) as the preview shows it. Immutable once built. */
struct MasterPreviewVersion
{
    WaveformPeaks peaks;               ///< sample 0 = timeline 0
    dsp::analysis::BandWaveform bands; ///< low / mid / high energy, for DJ-style colouring
    float integratedLufs = -100.0f;    ///< -100: silent
    float truePeakDb = -100.0f;

    /** Peak-to-loudness ratio (true peak minus integrated loudness), in dB; 0 when silent. */
    float getPlrDb() const noexcept;
};

/** Whether the master is squashed, from the mastered version's PLR and gain reduction. */
struct OverCompression
{
    static constexpr float plrWarningDb = 8.0f;        ///< PLR below this: heavily limited
    static constexpr float heavyReductionDb = 6.0f;    ///< gain reduction counted as heavy
    static constexpr double heavyReductionShare = 0.2; ///< ... warned about over this share of the track

    bool warn = false;
    float plrDb = 0.0f;
    double reductionShare = 0.0; ///< share of the track with more than heavyReductionDb of reduction
    juce::String text;           ///< e.g. "Heavily limited · PLR 6 dB" (empty when not warning)

    /** The warning for a PLR and a share of heavy gain reduction. A PLR of 0 or less means "no
        reading" (silence) and never warns by itself. Any thread. */
    static OverCompression assess(float plrDb, double reductionShare);
};

/** The preview: both versions of the whole arrangement and what is needed to draw them. */
struct MasterPreview
{
    std::shared_ptr<const ArrangementSnapshot> snapshot; ///< for its tempo (seek, playhead)
    double sampleRate = 0.0;
    /** Without master devices both point to the same version. */
    std::shared_ptr<const MasterPreviewVersion> original, mastered;
    bool hasChain = false;
    /** The limiter's output ceiling (dBTP) if the chain has an enabled limiter. */
    std::optional<float> ceilingDb;

    /** The whole arrangement's length in samples (known from the start, even in a partial preview). */
    juce::int64 totalSamples = 0;
    /** Samples rendered so far into both versions: totalSamples once complete. */
    juce::int64 renderedSamples = 0;
    /** False for a partial preview (see MasterPreviewFeed): its loudness readings aren't made yet, and
        its peaks end at renderedSamples. */
    bool complete = false;

    bool isEmpty() const noexcept { return original == nullptr || original->peaks.isEmpty(); }
    /** How far the render has got, 0..1. */
    double getProgress() const noexcept
    {
        if (complete || totalSamples <= 0)
            return 1.0;
        return static_cast<double>(renderedSamples) / static_cast<double>(totalSamples);
    }
    /** The over-compression warning for the mastered version. */
    OverCompression assess() const;
};

/** The latest partial preview of a running MasterPreviewJob, handed from its worker to the message
    thread: the worker post()s a new one every partialIntervalMs, replacing any not yet taken, and the
    view take()s the newest when it next paints. Shared (std::shared_ptr) between the job and the view,
    so either may go first. The lock is only held to swap a pointer; no object is freed under it. Any
    thread (not the audio thread). */
class MasterPreviewFeed
{
public:
    /** Makes `partial` the newest, dropping any not yet taken. */
    void post(std::shared_ptr<const MasterPreview> partial)
    {
        {
            const juce::SpinLock::ScopedLockType sl(lock);
            std::swap(latest, partial);
        }
        // `partial` now holds the one replaced, released here outside the lock.
    }

    /** The newest partial not yet taken, or null. */
    std::shared_ptr<const MasterPreview> take()
    {
        std::shared_ptr<const MasterPreview> result;
        const juce::SpinLock::ScopedLockType sl(lock);
        std::swap(result, latest);
        return result;
    }

private:
    juce::SpinLock lock;
    std::shared_ptr<const MasterPreview> latest;
};

/** A core::Job that renders the arrangement exactly as playback does (track devices, volumes, the
    master volume) and builds the preview of the ORIGINAL mix (before the master chain, whatever the
    A/B switch says) and the MASTERED one (through a fresh copy of the master chain, its latency
    compensated so both line up sample for sample).

    It streams: the mix is rendered block by block straight into the WaveformPeaks and band analysers
    and loudness meters, so it never holds the track in memory. The chain's gain reduction is read
    after every block and stored with the mastered peaks. Cancellable between blocks; progress 0..1.
    Created on the message thread, runs on a worker. */
class MasterPreviewJob : public core::Job
{
public:
    /** Samples rendered per block (also the gain-reduction resolution). */
    static constexpr int blockSize = 512;
    /** Samples per band-colour bin. */
    static constexpr int bandBinSamples = 1024;
    /** Wall-clock time between partial previews. */
    static constexpr double partialIntervalMs = 250.0;

    /** Called on the worker with each partial preview. */
    using PartialCallback = std::function<void(std::shared_ptr<const MasterPreview>)>;

    explicit MasterPreviewJob(MasterPreviewRequest request);

    /** Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The preview this job fills in. Keep the pointer before queueing the job; read it once the job
        has completed successfully. Message thread. */
    std::shared_ptr<const MasterPreview> getResult() const noexcept { return result; }

    /** Where the partial previews go while the job runs. Keep the pointer before queueing the job.
        Any thread. */
    std::shared_ptr<MasterPreviewFeed> getFeed() const noexcept { return feed; }

    /** The work itself, for tests: fills `out`. An empty arrangement gives an empty preview. `partial`, if
        set, is called every partialIntervalMs (and once at the start, with nothing rendered) with a
        partial preview. Any thread except the audio thread. */
    static juce::Result render(const MasterPreviewRequest& job, MasterPreview& out,
                               const std::atomic<bool>* cancel = nullptr,
                               const std::function<void(double)>& progress = {},
                               const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance(),
                               const PartialCallback& partial = {});

    /** The ceiling of the last enabled limiter in `chain`, if any. Any thread except the audio thread. */
    static std::optional<float> findCeilingDb(const model::EffectChainState& chain,
                                              const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

private:
    const MasterPreviewRequest request;
    std::shared_ptr<MasterPreview> result = std::make_shared<MasterPreview>();
    std::shared_ptr<MasterPreviewFeed> feed = std::make_shared<MasterPreviewFeed>();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterPreviewJob)
};

} // namespace gedit::engine
