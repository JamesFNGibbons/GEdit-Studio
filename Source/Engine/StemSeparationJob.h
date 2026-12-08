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

#pragma once

#include "AI/InferenceSession.h"
#include "AI/ProviderSelector.h"
#include "AI/Separation/ProviderFallbackSeparator.h"
#include "AI/Stems.h"
#include "Core/Jobs/Job.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace gedit::ai
{
class Separator;
}

namespace gedit::engine
{

/** What to separate. An empty `stems` means vocals and instrumental. */
struct StemSeparationRequest
{
    juce::File audioFile;
    ai::StemQuality quality = ai::StemQuality::ultra;
    std::vector<ai::Stem> stems;
};

/** One separated stem: a float32 WAV at the source's sample rate and length, sample-aligned with it. */
struct SeparatedStem
{
    ai::Stem stem;
    juce::File file;
};

/** How a separation ended. On failure (or cancellation, core::Job::isCancelledResult()) `stems` is
    empty. */
struct StemSeparationResult
{
    juce::Result result = juce::Result::ok();
    std::vector<SeparatedStem> stems;
};

/** Hears a separation's stems as they are written, e.g. engine::StemPreview for the Stems panel's live
    waveforms. Every method is called on the job's worker thread, in order. */
class StemSeparationObserver
{
public:
    virtual ~StemSeparationObserver() = default;

    /** The stems are about to be written: `stems` in the request's order, each `length` samples at
        `sampleRate` (the source's). Called once, and not at all when cached stems are reused. */
    virtual void separationStarted(const std::vector<ai::Stem>& stems, int length, double sampleRate) = 0;

    /** The next `numSamples` samples of stem `index` (into separationStarted's `stems`), exactly as
        written to its file: `audio` from `startSample`, two channels. */
    virtual void stemWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples) = 0;

    /** `numSamples` samples of stem `index` for positions [position, position + numSamples) of the
        stem, from `startSample` of `audio`: as stemWritten(), but anywhere, in any order (a
        separation that starts at the playhead and wraps round). Each sample arrives once per
        attempt. */
    virtual void stemRangeWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample,
                                  juce::int64 position, int numSamples)
    {
        juce::ignoreUnused(index, audio, startSample, position, numSamples);
    }

    /** What the separation is doing now, and on which engine (`onGpu`): a session being created
        (preparing), a GPU's first chunk being checked (checking), or separating. May come before
        separationStarted(). */
    virtual void phaseChanged(ai::SeparationPhase phase, bool onGpu) { juce::ignoreUnused(phase, onGpu); }

    /** A GPU failed part-way and the separation starts again from the beginning on the next engine
        (ai::ProviderFallbackSeparator): stemWritten() and draftWritten() start again from sample 0
        of each stem, with the same stems, length and rate (separationStarted() isn't called
        again). */
    virtual void separationRestarted() {}

    /** A separation of several passes (Ultra's ai::StemPipeline) is starting pass `pass` (1-based)
        of `numPasses`. Not called for a single model. */
    virtual void passChanged(int pass, int numPasses) { juce::ignoreUnused(pass, numPasses); }

    /** A draft of stem `index` while the final stems are still being made (Ultra's first pass):
        the next `numSamples` samples from sample 0, in order, as stemWritten() but not final. The
        final stems come later through stemWritten() / stemRangeWritten() and replace the drafts
        sample for sample. A stem may get no draft. */
    virtual void draftWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples)
    {
        juce::ignoreUnused(index, audio, startSample, numSamples);
    }
};

/** Where stems are cached and which separator makes them. The defaults are the app's; tests replace
    them. */
struct StemSeparationOptions
{
    /** Creates the separator for a quality. Empty: the ai::ModelCatalogue models, read from the
        default io::ModelStore, run where `acceleration` says (the CPU, or the provider the
        benchmark chose). Worker thread. */
    using SeparatorFactory = std::function<juce::Result(ai::StemQuality, std::unique_ptr<ai::Separator>&)>;

    juce::File cacheFolder;         // empty: StemSeparationJob::getDefaultCacheFolder()
    SeparatorFactory makeSeparator; // empty: the catalogue's model
    juce::String modelId;           // cache key when makeSeparator is set; else the catalogue's id

    /** Where the catalogue's models run (ignored when makeSeparator is set). automatic runs each
        model on the GPU first where GPU acceleration is available, checking its first chunk and
        falling back to Core ML, then the CPU (ai::ProviderFallbackSeparator); the app passes
        ai::AccelerationSettings::get(). */
    ai::AccelerationMode acceleration = ai::AccelerationMode::cpuOnly;

    /** Where acceleration decisions and Core ML's compiled models are kept. Empty: the default
        io::AccelerationCache folder. */
    juce::File accelerationCacheFolder;

    /** Where to separate first, in seconds into the file ("instant stems" from the playhead): the
        separation does from here to the end, then wraps round to the start, and the live previews
        fill in from here (StemSeparationObserver::stemRangeWritten). The stem files are identical
        either way. 0, a separator that can't start elsewhere (Ultra's pipeline, MDX-Net), or a file
        not at the model's rate (44.1 kHz): in order from the start. */
    double startSeconds = 0.0;

    /** Told about each stem as it is written (live previews). Optional. */
    std::shared_ptr<StemSeparationObserver> observer;
};

/** Background job: split an audio file into stems (vocals and instrumental today) and write them as
    float32 WAVs into the stem cache, "GEdit Studio Stems/<content hash>-<model id>/vocals.wav" ...
    next to the other caches. A repeat run on the same audio and model reuses the cached files.

    The file is read at its own rate, resampled to the model's rate (44.1 kHz) with
    dsp::SincResampler, separated, and the stems resampled back and cut to the source's exact length.
    Vocals + instrumental equal the decoded source (to float rounding): the instrumental is computed
    as source minus vocals at the source's rate.

    Memory (issue #102): all of it streams. The source is read block by block (io::AudioStreamReader),
    resampled on the fly (dsp::SincResampler::Stream), separated with ai::Separator::separateStream,
    and each stem goes to its file (io::AudioStreamWriter, committed only when the whole job
    succeeds) as soon as it is final. So besides the model, only the separator's window (one model
    chunk) and a block or two of each stem are held, however long the track. The separator, and
    with it the model's ONNX Runtime / Core ML session, is released as soon as separation ends.

    Add it to the app's core::JobQueue; progress, status and cancel go through its JobContext.
    `onFinished` is called exactly once, on the message thread, when run() ends (also on failure and
    cancellation). */
class StemSeparationJob final : public core::Job
{
public:
    /** Any thread. */
    StemSeparationJob(StemSeparationRequest, std::function<void(StemSeparationResult)> onFinished);

    /** As above, with a different cache folder or separator (tests). Any thread. */
    StemSeparationJob(StemSeparationRequest, std::function<void(StemSeparationResult)> onFinished,
                      StemSeparationOptions options);

    /** Does the work and posts the result to the message thread. Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The work of run(), returning the result instead of posting it. Worker thread. */
    static StemSeparationResult separate(const StemSeparationRequest& request, const StemSeparationOptions& options,
                                         core::JobContext& context);

    /** The default separator for `quality`, from the default io::ModelStore, each model with the
        catalogue's options (ai::ModelCatalogue::getInferenceOptions(): the RoFormers on the CPU).
        Fails, naming the model, if any model `quality` needs isn't installed. Fast loads its one
        model now; ultra returns an ai::StemPipeline of factory members, so each model is loaded
        only for its own passes and one is in memory at a time. core::MemoryGuard is checked before
        each model is read. Worker thread. */
    static juce::Result makeCatalogueSeparator(ai::StemQuality quality, std::unique_ptr<ai::Separator>& separator);

    /** How the catalogue's models run in one job. */
    struct CatalogueRun
    {
        /** cpuOnly: every model on the CPU, as makeCatalogueSeparator(quality, separator) does.
            automatic (where GPU acceleration is available): each model GPU first, wrapped in an
            ai::ProviderFallbackSeparator over ai::ProviderSelector::getTryOrder(), which records
            what worked and what failed in the io::AccelerationCache. Nothing is benchmarked. */
        ai::AccelerationMode acceleration = ai::AccelerationMode::cpuOnly;

        /** Where decisions and Core ML's compiled models are kept; empty: the default folder. */
        juce::File accelerationCacheFolder;

        /** Told what each model is doing (worker thread). Optional. */
        std::function<void(ai::SeparationPhase, ai::ExecutionProvider)> phaseChanged;

        /** Providers that failed during this job, by model id, so a separation that starts again
            skips them even if their failure couldn't be stored. Optional. */
        std::shared_ptr<std::map<juce::String, std::vector<ai::ExecutionProvider>>> failed;

        /** The stems the job writes (empty: every stem). Ultra runs only the models they need
            (ai::ModelCatalogue::getPipelineFor(quality, wanted)), and only those must be installed. */
        std::vector<ai::Stem> wanted;
    };

    /** makeCatalogueSeparator() running the models as `run` says. Worker thread. */
    static juce::Result makeCatalogueSeparator(ai::StemQuality quality, std::unique_ptr<ai::Separator>& separator,
                                               const CatalogueRun& run);

    /** How many times a separation starts again after a GPU failed part-way, before giving up. */
    static constexpr int maxAttempts = 3;

    /** "GEdit Studio Stems" next to the settings file. Any thread. */
    static juce::File getDefaultCacheFolder();

    /** File name of a stem in a cache folder: "vocals.wav". Any thread. */
    static juce::String getStemFileName(ai::Stem stem);

private:
    StemSeparationRequest request;
    std::function<void(StemSeparationResult)> onFinished;
    StemSeparationOptions options;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemSeparationJob)
};

} // namespace gedit::engine
