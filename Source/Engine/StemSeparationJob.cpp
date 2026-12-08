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

#include "Engine/StemSeparationJob.h"

#include "AI/Separation/MdxSeparator.h"
#include "AI/Separation/ModelCatalogue.h"
#include "AI/Separation/ProviderFallbackSeparator.h"
#include "AI/Separation/StemPipeline.h"
#include "Core/MemoryGuard.h"
#include "DSP/Resampling/SincResampler.h"
#include "IO/AccelerationCache.h"
#include "IO/AppSettings.h"
#include "IO/AudioFormats.h"
#include "IO/AudioStreamReader.h"
#include "IO/AudioStreamWriter.h"
#include "IO/ContentHash.h"
#include "IO/ModelStore.h"
#include "IO/SampleSpool.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::engine
{

namespace
{
juce::Result notInstalled(const ai::ModelInfo& model)
{
    return juce::Result::fail("The " + model.displayName + " model isn't installed yet.");
}

/** Loads one catalogue model from `store` as a separator, with `options`. Checks core::MemoryGuard
    first, so a large model isn't read into memory the computer doesn't have. The model's bytes are
    read into a buffer that ai::ModelCatalogue::createSeparator() frees as soon as the session
    exists: only ONNX Runtime's own copy of the weights stays. */
juce::Result loadCatalogueModel(const ai::ModelInfo& model, const io::ModelStore& store,
                                const ai::InferenceOptions& options, std::unique_ptr<ai::Separator>& separator)
{
    separator.reset();
    if (!ai::ModelCatalogue::isInstalled(model, store))
        return notInstalled(model);
    if (const auto memory = core::MemoryGuard::check(); memory.failed())
        return memory;

    auto error = juce::Result::ok();
    separator = ai::ModelCatalogue::createSeparator(model, store, options, &error);
    if (separator == nullptr)
        return error.failed() ? error : juce::Result::fail("The " + model.displayName + " model couldn't be loaded.");
    return juce::Result::ok();
}

bool contains(const std::vector<ai::ExecutionProvider>& providers, ai::ExecutionProvider provider)
{
    return std::find(providers.begin(), providers.end(), provider) != providers.end();
}

/** The separator for one catalogue model as `run` says: GPU first (an ai::ProviderFallbackSeparator
    over the providers ai::ProviderSelector::getTryOrder() gives, less any that failed earlier in this
    job), or, when only the CPU is left, the model on the CPU, loaded now. */
juce::Result makeModelSeparator(const ai::ModelInfo& model, const StemSeparationJob::CatalogueRun& run,
                                std::unique_ptr<ai::Separator>& separator)
{
    separator.reset();
    const auto key = ai::ProviderSelector::getCacheKey(model);
    const auto cacheFolder = run.accelerationCacheFolder == juce::File() ? io::AccelerationCache::getDefaultFolder()
                                                                         : run.accelerationCacheFolder;

    std::vector<ai::ExecutionProvider> order{ai::ExecutionProvider::cpu};
    juce::String runtimeVersion;
    if (run.acceleration != ai::AccelerationMode::cpuOnly && ai::isGpuAccelerationAvailable() &&
        ai::ModelCatalogue::canUseGpu(model.id))
    {
        const auto environment = ai::ProviderSelector::Environment::forThisComputer(model.sizeBytes);
        runtimeVersion = environment.runtimeVersion;
        const io::AccelerationCache cache(cacheFolder);
        order = ai::ProviderSelector::getTryOrder(key, run.acceleration, environment, cache);
        if (run.failed != nullptr)
            if (const auto found = run.failed->find(model.id); found != run.failed->end())
            {
                const auto& failedHere = found->second;
                order.erase(std::remove_if(order.begin(), order.end(), [&failedHere](ai::ExecutionProvider p)
                                           { return p != ai::ExecutionProvider::cpu && contains(failedHere, p); }),
                            order.end());
            }
    }

    // Only the CPU: loaded now, exactly as before GPU acceleration.
    if (order.size() <= 1)
    {
        if (run.phaseChanged)
            run.phaseChanged(ai::SeparationPhase::preparing, ai::ExecutionProvider::cpu);
        const io::ModelStore store;
        const auto loaded =
            loadCatalogueModel(model, store, ai::ModelCatalogue::getInferenceOptions(model.id), separator);
        if (loaded.wasOk() && run.phaseChanged)
            run.phaseChanged(ai::SeparationPhase::separating, ai::ExecutionProvider::cpu);
        return loaded;
    }

    double rate = 0.0;
    std::vector<ai::Stem> stems;
    if (const auto described = ai::ModelCatalogue::describeModel(model, rate, stems); described.failed())
        return described;

    // What happens is written to the model's decision file as it happens, so a provider that fails
    // or crashes the app is never tried again for it ("Re-test" in Settings > Models forgets).
    ai::ProviderFallbackSeparator::Hooks hooks;
    hooks.phaseChanged = run.phaseChanged;
    hooks.trying = [key, runtimeVersion, cacheFolder](ai::ExecutionProvider provider)
    { ai::ProviderSelector::recordTrying(key, provider, runtimeVersion, io::AccelerationCache(cacheFolder)); };
    hooks.abandoned = [key, runtimeVersion, cacheFolder](ai::ExecutionProvider)
    { ai::ProviderSelector::recordAbandoned(key, runtimeVersion, io::AccelerationCache(cacheFolder)); };
    hooks.succeeded = [key, runtimeVersion, cacheFolder](ai::ExecutionProvider provider)
    {
        const auto stored =
            ai::ProviderSelector::recordSuccess(key, provider, runtimeVersion, io::AccelerationCache(cacheFolder));
        juce::ignoreUnused(stored); // not stored: the GPU is simply tried first again next time
    };
    hooks.failed = [key, runtimeVersion, cacheFolder, failed = run.failed,
                    modelId = model.id](ai::ExecutionProvider provider, const juce::String& reason)
    {
        DBG("Stem separation: " << ai::getEngineName(provider) << " failed for " << modelId << ": " << reason);
        const auto stored = ai::ProviderSelector::recordFailure(key, provider, reason, runtimeVersion,
                                                                io::AccelerationCache(cacheFolder));
        juce::ignoreUnused(stored);
        if (failed != nullptr)
            (*failed)[modelId].push_back(provider);
    };
    hooks.footprint = [] { return core::MemoryGuard::queryProcessFootprintBytes(); };
    hooks.footprintBudget = [] { return ai::FootprintBudget::forThisComputer(); };

    auto make = [model, key, cacheFolder](ai::ExecutionProvider provider, std::unique_ptr<ai::Separator>& made)
    {
        // Core ML compiles into the model's cache folder, once; without it, into a temporary one.
        juce::File coreMLCache;
        if (provider == ai::ExecutionProvider::coreml)
        {
            const io::AccelerationCache cache(cacheFolder);
            if (cache.createCoreMLCacheFolder(key).wasOk())
                coreMLCache = cache.getCoreMLCacheFolder(key);
        }
        const io::ModelStore store;
        return loadCatalogueModel(model, store,
                                  ai::ModelCatalogue::getInferenceOptions(model.id, provider, coreMLCache), made);
    };

    separator = std::make_unique<ai::ProviderFallbackSeparator>(std::move(order), std::move(make), std::move(hooks),
                                                                model.id, rate, std::move(stems));
    return juce::Result::ok();
}
} // namespace

juce::Result StemSeparationJob::makeCatalogueSeparator(ai::StemQuality quality,
                                                       std::unique_ptr<ai::Separator>& separator)
{
    return makeCatalogueSeparator(quality, separator, CatalogueRun{});
}

juce::Result StemSeparationJob::makeCatalogueSeparator(ai::StemQuality quality,
                                                       std::unique_ptr<ai::Separator>& separator,
                                                       const CatalogueRun& run)
{
    separator.reset();

    const auto pipeline = ai::ModelCatalogue::getPipelineFor(quality, run.wanted);
    if (pipeline.empty())
        return juce::Result::fail("No separation model is available for this quality.");

    // Every model must be installed before any is loaded.
    const io::ModelStore store;
    for (const auto& spec : pipeline)
        if (!ai::ModelCatalogue::isInstalled(spec.model, store))
            return notInstalled(spec.model);

    // Fast and balanced: their single model, run straight (it makes the instrumental itself), on the
    // GPU first where the model can use it.
    if (quality != ai::StemQuality::ultra)
        return makeModelSeparator(pipeline.front().model, run, separator);

    // Ultra: the catalogue members the wanted stems need, with their TTA and weights, in an
    // ai::StemPipeline. Each member is a factory, so its model is loaded just before its passes and
    // released before the next one is loaded: one large model in memory at a time.
    std::vector<ai::Stem> outputs;
    if (const auto described = ai::ModelCatalogue::describePipeline(pipeline, outputs); described.failed())
        return described;
    std::vector<ai::StemPipeline::Member> members;
    for (const auto& spec : pipeline)
    {
        ai::StemPipeline::Member member;
        if (const auto described = ai::ModelCatalogue::describeModel(spec.model, member.sampleRate, member.stems);
            described.failed())
            return described;
        member.modelId = spec.model.id;
        member.providerDescription = run.acceleration == ai::AccelerationMode::cpuOnly ? "CPU" : "GPU first";
        member.testTimeAugmentation = spec.testTimeAugmentation;
        member.weights = spec.weights;
        member.factory = [model = spec.model, run](juce::Result& error) -> std::unique_ptr<ai::Separator>
        {
            std::unique_ptr<ai::Separator> made;
            error = makeModelSeparator(model, run, made);
            return made;
        };
        members.push_back(std::move(member));
    }
    separator = std::make_unique<ai::StemPipeline>(std::move(members), std::move(outputs));
    return juce::Result::ok();
}

namespace
{
// Samples read from the source per block on the way to the model (about 1.5 s at 44.1 kHz), and
// the most silence written at once when a stem is padded to the source's length.
constexpr int blockSize = 65536;

/** The mix at the model's rate, pulled block by block from the source file and resampled on the fly
    when the rates differ: what the separator reads (ai::Separator::MixReader). Holds one block of
    the source and of the resampled mix. */
class ModelInput
{
public:
    /** `resampler` (source rate to model rate) may be null when the rates are the same. */
    ModelInput(io::AudioStreamReader& sourceToUse, const dsp::SincResampler* resampler) : source(sourceToUse)
    {
        if (resampler != nullptr)
            stream = std::make_unique<dsp::SincResampler::Stream>(*resampler, 2, source.getLength());
    }

    juce::Result read(juce::AudioBuffer<float>& dest, int destStart, int numSamples)
    {
        if (stream == nullptr)
            return source.read(dest, destStart, numSamples);

        while (numSamples > 0)
        {
            if (readyCount > 0)
            {
                const auto count = std::min(numSamples, readyCount);
                for (int c = 0; c < 2; ++c)
                    dest.copyFrom(c, destStart, ready, c, readyStart, count);
                readyStart += count;
                readyCount -= count;
                destStart += count;
                numSamples -= count;
            }
            else if (source.getPosition() < source.getLength())
            {
                const auto count = std::min(blockSize, source.getLength() - source.getPosition());
                if (const auto loaded = source.read(block, 0, count); loaded.failed())
                    return loaded;
                readyStart = 0;
                readyCount = stream->push(block, 0, count, ready);
            }
            else if (!ended)
            {
                ended = true;
                readyStart = 0;
                readyCount = stream->finish(ready);
            }
            else
            {
                dest.clear(destStart, numSamples); // past the end of the mix
                break;
            }
        }
        return juce::Result::ok();
    }

private:
    io::AudioStreamReader& source;
    std::unique_ptr<dsp::SincResampler::Stream> stream;
    juce::AudioBuffer<float> block{2, blockSize}, ready;
    int readyStart = 0, readyCount = 0;
    bool ended = false;
};

/** Writes the separator's stems (at the model's rate) to the stem files at the source's rate and
    exact length as they arrive: what the separator writes to (ai::Separator::StemWriter). Each stem
    is resampled back on the fly, cut to the source's length, and padded with silence if it falls
    short. With both vocals and instrumental, the instrumental is the source minus the vocals at the
    source's rate, so the pair nulls exactly against the source; for that the source is read a
    second time, in step with the vocals. Holds about one block of each stem. */
class StemOutput
{
public:
    /** `resampler` (model rate to source rate) may be null when the rates are the same. */
    StemOutput(io::AudioFormats& formatsToUse, std::vector<ai::Stem> producedStems,
               const dsp::SincResampler* resamplerToUse, int stemLengthAtModelRate, int sourceLength)
        : formats(formatsToUse),
          produced(std::move(producedStems)),
          resampler(resamplerToUse),
          modelLength(stemLengthAtModelRate),
          length(sourceLength)
    {
    }

    /** Opens a file for each of `wanted` (all of them among the produced stems). */
    juce::Result open(const std::vector<SeparatedStem>& wanted, const juce::File& sourceFile, double sourceRate)
    {
        const auto indexOf = [this](ai::Stem stem)
        { return static_cast<size_t>(std::find(produced.begin(), produced.end(), stem) - produced.begin()); };
        const auto vocals = indexOf(ai::Stem::vocals);
        const bool complementary = vocals < produced.size() && indexOf(ai::Stem::instrumental) < produced.size();

        for (const auto& stem : wanted)
        {
            Output out;
            out.complement = complementary && stem.stem == ai::Stem::instrumental;
            out.from = out.complement ? vocals : indexOf(stem.stem);
            if (out.from >= produced.size())
                return juce::Result::fail("This model can't separate " + ai::getStemName(stem.stem) + " yet.");

            out.file = std::make_unique<io::AudioStreamWriter>(formats);
            if (const auto opened = out.file->open(stem.file, sourceRate, 2); opened.failed())
                return opened;

            if (out.complement && mix == nullptr)
            {
                mix = std::make_unique<io::AudioStreamReader>(formats);
                if (const auto opened = mix->open(sourceFile); opened.failed())
                    return opened;
            }
            if (std::find(sources.begin(), sources.end(), out.from) == sources.end())
                sources.push_back(out.from);
            outputs.push_back(std::move(out));
        }

        back.resize(produced.size());
        delivered.assign(produced.size(), 0);
        if (resampler != nullptr)
            for (const auto p : sources)
                back[p] = std::make_unique<dsp::SincResampler::Stream>(*resampler, 2, modelLength);
        return juce::Result::ok();
    }

    juce::Result write(const std::vector<juce::AudioBuffer<float>>& stems, int start, int numSamples)
    {
        if (stems.size() != produced.size())
            return juce::Result::fail("The separator returned the wrong number of stems.");

        for (const auto p : sources)
        {
            const auto& stem = stems[p];
            if (stem.getNumChannels() != 2 || start < 0 || numSamples < 0 || start + numSamples > stem.getNumSamples())
                return juce::Result::fail("The separator returned audio of the wrong size.");

            if (back[p] != nullptr)
            {
                const auto count = back[p]->push(stem, start, numSamples, resampled);
                if (const auto done = deliver(p, resampled, 0, count); done.failed())
                    return done;
            }
            else if (const auto done = deliver(p, stem, start, numSamples); done.failed())
                return done;
        }
        return juce::Result::ok();
    }

    /** Tells `observer` (may be null) about every stem written from now on. */
    void setObserver(StemSeparationObserver* observerToUse) noexcept { observer = observerToUse; }

    /** After the last write(): writes what the resamplers still hold, pads every stem with silence
        to the source's length and puts the files in place. */
    juce::Result finish()
    {
        for (const auto p : sources)
        {
            if (back[p] != nullptr)
            {
                const auto count = back[p]->finish(resampled);
                if (const auto done = deliver(p, resampled, 0, count); done.failed())
                    return done;
            }

            while (delivered[p] < length)
            {
                if (silence.getNumSamples() == 0)
                {
                    silence.setSize(2, blockSize);
                    silence.clear();
                }
                const auto count = std::min(blockSize, length - delivered[p]);
                if (const auto done = deliver(p, silence, 0, count); done.failed())
                    return done;
            }
        }

        for (auto& out : outputs)
            if (const auto committed = out.file->commit(); committed.failed())
                return committed;
        return juce::Result::ok();
    }

private:
    /** One stem file: fed from produced stem `from`, or with the source minus it (`complement`). */
    struct Output
    {
        size_t from = 0;
        bool complement = false;
        std::unique_ptr<io::AudioStreamWriter> file;
    };

    /** Hands the next `numSamples` source-rate samples of produced stem `p` to its files, up to the
        source's length. */
    juce::Result deliver(size_t p, const juce::AudioBuffer<float>& buffer, int start, int numSamples)
    {
        const auto count = std::min(numSamples, length - delivered[p]);
        if (count <= 0)
            return juce::Result::ok();

        for (size_t index = 0; index < outputs.size(); ++index)
        {
            auto& out = outputs[index];
            if (out.from != p)
                continue;
            if (!out.complement)
            {
                if (const auto written = out.file->write(buffer, start, count); written.failed())
                    return written;
                if (observer != nullptr)
                    observer->stemWritten(index, buffer, start, count);
                continue;
            }

            if (difference.getNumSamples() < count)
                difference.setSize(2, count);
            if (const auto loaded = mix->read(difference, 0, count); loaded.failed())
                return loaded;
            for (int c = 0; c < 2; ++c)
            {
                auto* d = difference.getWritePointer(c);
                const auto* v = buffer.getReadPointer(c, start);
                for (int i = 0; i < count; ++i)
                    d[i] -= v[i];
            }
            if (const auto written = out.file->write(difference, 0, count); written.failed())
                return written;
            if (observer != nullptr)
                observer->stemWritten(index, difference, 0, count);
        }
        delivered[p] += count;
        return juce::Result::ok();
    }

    io::AudioFormats& formats;
    std::vector<ai::Stem> produced;
    const dsp::SincResampler* resampler;
    int modelLength, length;

    std::vector<Output> outputs;
    std::vector<size_t> sources;                                   // produced stems the outputs need
    std::vector<std::unique_ptr<dsp::SincResampler::Stream>> back; // by produced stem; null: no resampling
    std::vector<int> delivered;                                    // by produced stem, at the source's rate
    std::unique_ptr<io::AudioStreamReader> mix;                    // the source again, for complements
    juce::AudioBuffer<float> resampled, difference, silence;
    StemSeparationObserver* observer = nullptr; // live previews; may be null
};

/** Ultra's live drafts: the first model's stems while its pass streams (ai::StemPipeline::setDraftWriter),
    handed to the observer (StemSeparationObserver::draftWritten) at the source's rate and length, as
    StemOutput hands on the final stems: each wanted stem from the model's stem of that name, and the
    instrumental, when the model makes vocals, as the source minus them. A wanted stem the model
    doesn't make gets no draft. Nothing goes to a file; the final stems replace the drafts. A
    draft that goes wrong only stops the drafts, never the separation. Holds a block of each stem
    and, for the instrumental, a reader of the source. Worker thread. */
class DraftOutput
{
public:
    /** `resampler` (model rate to source rate) may be null when the rates are the same. */
    DraftOutput(io::AudioFormats& formatsToUse, std::vector<ai::Stem> wantedStems, juce::File source,
                const dsp::SincResampler* resamplerToUse, int stemLengthAtModelRate, int sourceLength,
                StemSeparationObserver& observerToUse)
        : formats(formatsToUse),
          wanted(std::move(wantedStems)),
          sourceFile(std::move(source)),
          resampler(resamplerToUse),
          modelLength(stemLengthAtModelRate),
          length(sourceLength),
          observer(observerToUse)
    {
    }

    /** The pipeline's DraftWriter. Always ok: a draft that fails is dropped. */
    juce::Result write(const std::vector<ai::Stem>& made, const std::vector<juce::AudioBuffer<float>>& stems, int start,
                       int numSamples)
    {
        if (stopped)
            return juce::Result::ok();
        if (const auto done = writeDraft(made, stems, start, numSamples); done.failed())
        {
            DBG("Stem separation: no more drafts: " << done.getErrorMessage());
            stopped = true;
        }
        return juce::Result::ok();
    }

    /** After the draft's last write (the next member is starting): hands on what the resamplers
        still hold. No more drafts after it. */
    void finish()
    {
        if (stopped)
            return;
        stopped = true;
        for (const auto p : sources)
            if (back[p] != nullptr)
            {
                const auto count = back[p]->finish(resampled);
                if (deliver(p, resampled, 0, count).failed())
                    return;
            }
    }

private:
    /** Which wanted stem comes from which of `made`, the first time. */
    juce::Result map(const std::vector<ai::Stem>& made)
    {
        produced = made;
        const auto indexOf = [this](ai::Stem stem)
        { return static_cast<size_t>(std::find(produced.begin(), produced.end(), stem) - produced.begin()); };
        const auto vocals = indexOf(ai::Stem::vocals);

        for (size_t index = 0; index < wanted.size(); ++index)
        {
            Output out;
            out.index = index;
            out.complement = wanted[index] == ai::Stem::instrumental && vocals < produced.size();
            out.from = out.complement ? vocals : indexOf(wanted[index]);
            if (out.from >= produced.size())
                continue; // no draft of this one

            if (out.complement && mix == nullptr)
            {
                mix = std::make_unique<io::AudioStreamReader>(formats);
                if (const auto opened = mix->open(sourceFile); opened.failed())
                    return opened;
            }
            if (std::find(sources.begin(), sources.end(), out.from) == sources.end())
                sources.push_back(out.from);
            outputs.push_back(out);
        }

        back.resize(produced.size());
        delivered.assign(produced.size(), 0);
        if (resampler != nullptr)
            for (const auto p : sources)
                back[p] = std::make_unique<dsp::SincResampler::Stream>(*resampler, 2, modelLength);
        mapped = true;
        return juce::Result::ok();
    }

    juce::Result writeDraft(const std::vector<ai::Stem>& made, const std::vector<juce::AudioBuffer<float>>& stems,
                            int start, int numSamples)
    {
        if (!mapped)
            if (const auto ready = map(made); ready.failed())
                return ready;
        if (made != produced || stems.size() != produced.size())
            return juce::Result::fail("The draft's stems changed.");

        for (const auto p : sources)
        {
            const auto& stem = stems[p];
            if (stem.getNumChannels() != 2 || start < 0 || numSamples < 0 || start + numSamples > stem.getNumSamples())
                return juce::Result::fail("The draft is the wrong size.");

            if (back[p] != nullptr)
            {
                const auto count = back[p]->push(stem, start, numSamples, resampled);
                if (const auto done = deliver(p, resampled, 0, count); done.failed())
                    return done;
            }
            else if (const auto done = deliver(p, stem, start, numSamples); done.failed())
                return done;
        }
        return juce::Result::ok();
    }

    /** Hands the next `numSamples` source-rate samples of produced stem `p` to the observer, up to
        the source's length. */
    juce::Result deliver(size_t p, const juce::AudioBuffer<float>& buffer, int start, int numSamples)
    {
        const auto count = std::min(numSamples, length - delivered[p]);
        if (count <= 0)
            return juce::Result::ok();

        for (const auto& out : outputs)
        {
            if (out.from != p)
                continue;
            if (!out.complement)
            {
                observer.draftWritten(out.index, buffer, start, count);
                continue;
            }

            if (difference.getNumSamples() < count)
                difference.setSize(2, count);
            if (const auto loaded = mix->read(difference, 0, count); loaded.failed())
                return loaded;
            for (int c = 0; c < 2; ++c)
            {
                auto* d = difference.getWritePointer(c);
                const auto* v = buffer.getReadPointer(c, start);
                for (int i = 0; i < count; ++i)
                    d[i] -= v[i];
            }
            observer.draftWritten(out.index, difference, 0, count);
        }
        delivered[p] += count;
        return juce::Result::ok();
    }

    /** One drafted stem: wanted[index], from produced stem `from`, or the source minus it. */
    struct Output
    {
        size_t index = 0;
        size_t from = 0;
        bool complement = false;
    };

    io::AudioFormats& formats;
    const std::vector<ai::Stem> wanted;
    const juce::File sourceFile;
    const dsp::SincResampler* resampler;
    const int modelLength, length;
    StemSeparationObserver& observer;

    bool mapped = false, stopped = false;
    std::vector<ai::Stem> produced;
    std::vector<Output> outputs;
    std::vector<size_t> sources;                                   // produced stems the drafts need
    std::vector<std::unique_ptr<dsp::SincResampler::Stream>> back; // by produced stem; null: no resampling
    std::vector<int> delivered;                                    // by produced stem, at the source's rate
    std::unique_ptr<io::AudioStreamReader> mix;                    // the source again, for the instrumental
    juce::AudioBuffer<float> resampled, difference;
};

/** The status line and the previews' phase while separating: "Preparing the GPU...", "Checking the
    GPU...", then "Separating on the GPU, 4.2x real time"; with several passes (Ultra) each starts
    "Pass 1 of 3 · ". The speed is the track seconds separated per second since the current model
    began separating, measured from the job's progress (over the whole job, so Ultra's several
    passes count once: 0.3x means the whole job takes about three times the track's length).
    Worker thread. */
class SeparationStatus
{
public:
    SeparationStatus(core::JobContext& contextToUse, StemSeparationObserver* observerToUse, double trackSeconds)
        : context(contextToUse),
          observer(observerToUse),
          seconds(trackSeconds)
    {
    }

    void setPhase(ai::SeparationPhase newPhase, ai::ExecutionProvider provider)
    {
        phase = newPhase;
        onGpu = provider != ai::ExecutionProvider::cpu;
        if (observer != nullptr)
            observer->phaseChanged(phase, onGpu);
        if (phase == ai::SeparationPhase::separating)
        {
            since = juce::Time::getMillisecondCounterHiRes();
            progressSince = progress;
            shownAt = since;
        }
        context.setStatus(describe(0.0));
    }

    /** A separation of several passes (Ultra) is on pass `pass` (1-based) of `count`: the status
        line starts "Pass 2 of 3 · ". */
    void setPass(int newPass, int count)
    {
        pass = newPass;
        numPasses = count;
        if (observer != nullptr)
            observer->passChanged(pass, numPasses);
        context.setStatus(describe(0.0));
    }

    /** The separator's progress, 0..1. */
    void setProgress(double proportion)
    {
        progress = proportion;
        context.setProgress(0.02 + 0.96 * proportion);
        if (phase != ai::SeparationPhase::separating || seconds <= 0.0)
            return;

        // Once a second at most, and only after a second of separating: steadier numbers.
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto elapsed = (now - since) / 1000.0;
        if (elapsed < 1.0 || now - shownAt < 1000.0 || !(progress > progressSince))
            return;
        shownAt = now;
        context.setStatus(describe((progress - progressSince) * seconds / elapsed));
    }

private:
    juce::String describe(double speed) const
    {
        const auto separator = juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")); // " · "
        juce::String text;
        if (numPasses > 1)
            text << "Pass " << pass << " of " << numPasses << separator;

        switch (phase)
        {
            case ai::SeparationPhase::preparing:
                return text + juce::String(juce::CharPointer_UTF8(onGpu ? "Preparing the GPU\xe2\x80\xa6"
                                                                        : "Loading the model\xe2\x80\xa6"));
            case ai::SeparationPhase::checking:
                return text + juce::String(juce::CharPointer_UTF8("Checking the GPU\xe2\x80\xa6"));
            case ai::SeparationPhase::separating: break;
        }

        text << (onGpu ? "Separating on the GPU" : "Separating on the CPU");
        if (speed > 0.0)
            text << separator << juce::String(speed, 1) << juce::String(juce::CharPointer_UTF8("\xc3\x97 real time"));
        return text;
    }

    core::JobContext& context;
    StemSeparationObserver* observer;
    const double seconds; // the track's length

    ai::SeparationPhase phase = ai::SeparationPhase::preparing;
    bool onGpu = false;
    int pass = 0, numPasses = 0; // numPasses 0 or 1: a single model, no "Pass n of m"
    double progress = 0.0, progressSince = 0.0;
    double since = 0.0, shownAt = 0.0; // ms
};

/** Where a separator's description ("WebGPU", "CoreML + CPU", "CPU") says it runs. */
ai::ExecutionProvider getProviderFromDescription(const juce::String& description)
{
    if (description.startsWith("WebGPU"))
        return ai::ExecutionProvider::webGpu;
    if (description.startsWith("CoreML"))
        return ai::ExecutionProvider::coreml;
    return ai::ExecutionProvider::cpu;
}

/** "Instant stems": separates from `firstSample` to the end first, then from the start
    (ai::Separator::separateFrom), for a source at the model's rate. The separator reads the mix
    anywhere and writes its stems out of order, so:
    - the mix is decoded once into a raw float scratch spool (the decoder only reads in order);
    - each produced stem goes into its own scratch spool at its place (io::SampleSpool::writeAt), and
      the previews get each stretch as it comes (StemSeparationObserver::stemRangeWritten);
    - at the end the spools are read in order through the same StemOutput the in-order path uses,
      so the stem files are identical to an in-order run's.
    The spools are deleted with their objects. The separator is released before the files are
    assembled. */
juce::Result separateFromPlayhead(std::unique_ptr<ai::Separator>& separator, io::AudioFormats& formats,
                                  io::AudioStreamReader& source, int firstSample, const std::vector<ai::Stem>& produced,
                                  const std::vector<ai::Stem>& wanted, const std::vector<SeparatedStem>& files,
                                  const juce::File& audioFile, StemSeparationObserver* observer, bool& observerStarted,
                                  SeparationStatus& status, core::JobContext& context)
{
    const auto length = source.getLength();
    const auto sourceRate = source.getSampleRate();
    const auto scratch =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("GEdit Studio Separation");
    const auto prefix = juce::Uuid().toString();

    // The mix, decoded once.
    auto error = juce::Result::ok();
    const auto mixSpool = io::SampleSpool::create(scratch.getChildFile(prefix + "-mix.f32"), 2, error);
    if (mixSpool == nullptr)
        return error;
    {
        juce::AudioBuffer<float> block(2, blockSize);
        for (int at = 0; at < length;)
        {
            if (context.isCancelled())
                return core::Job::cancelledResult();
            const auto count = std::min(blockSize, length - at);
            if (const auto loaded = source.read(block, 0, count); loaded.failed())
                return loaded;
            if (const auto kept = mixSpool->append(block, 0, count); kept.failed())
                return kept;
            at += count;
        }
    }

    // A spool per produced stem.
    std::vector<std::shared_ptr<io::SampleSpool>> stemSpools;
    for (size_t p = 0; p < produced.size(); ++p)
    {
        auto spool = io::SampleSpool::create(
            scratch.getChildFile(prefix + "-" + juce::String(static_cast<int>(p)) + ".f32"), 2, error);
        if (spool == nullptr)
            return error;
        stemSpools.push_back(std::move(spool));
    }

    // Each previewed stem: a produced stem, or (with vocals and instrumental both made) the source
    // minus the vocals, as StemOutput writes the instrumental.
    struct Previewed
    {
        size_t from = 0;
        bool complement = false;
    };
    std::vector<Previewed> previewed;
    {
        const auto indexOf = [&produced](ai::Stem stem)
        { return static_cast<size_t>(std::find(produced.begin(), produced.end(), stem) - produced.begin()); };
        const auto vocals = indexOf(ai::Stem::vocals);
        const bool complementary = vocals < produced.size() && indexOf(ai::Stem::instrumental) < produced.size();
        for (const auto stem : wanted)
        {
            Previewed entry;
            entry.complement = complementary && stem == ai::Stem::instrumental;
            entry.from = entry.complement ? vocals : indexOf(stem);
            previewed.push_back(entry);
        }
    }

    io::SampleSpool::Reader mixReader(mixSpool), previewMix(mixSpool);
    const ai::Separator::MixRangeReader readAt =
        [&mixReader](juce::AudioBuffer<float>& dest, int destStart, int position, int count)
    {
        mixReader.read(position, dest, destStart, count); // zeros past the end
        return juce::Result::ok();
    };

    juce::AudioBuffer<float> difference;
    const ai::Separator::StemRangeWriter writeAt = [&](const std::vector<juce::AudioBuffer<float>>& stems, int start,
                                                       int position, int count) -> juce::Result
    {
        if (stems.size() != produced.size())
            return juce::Result::fail("The separator returned the wrong number of stems.");
        const auto n = std::min(count, length - position);
        if (n <= 0 || position < 0)
            return juce::Result::ok();

        for (size_t p = 0; p < produced.size(); ++p)
        {
            if (stems[p].getNumChannels() != 2 || start < 0 || start + n > stems[p].getNumSamples())
                return juce::Result::fail("The separator returned audio of the wrong size.");
            if (const auto kept = stemSpools[p]->writeAt(position, stems[p], start, n); kept.failed())
                return kept;
        }

        if (observer != nullptr)
            for (size_t i = 0; i < previewed.size(); ++i)
            {
                const auto& entry = previewed[i];
                if (entry.from >= stems.size())
                    continue;
                if (!entry.complement)
                {
                    observer->stemRangeWritten(i, stems[entry.from], start, position, n);
                    continue;
                }
                if (difference.getNumSamples() < n)
                    difference.setSize(2, n);
                previewMix.read(position, difference, 0, n);
                for (int c = 0; c < 2; ++c)
                {
                    auto* d = difference.getWritePointer(c);
                    const auto* v = stems[entry.from].getReadPointer(c, start);
                    for (int k = 0; k < n; ++k)
                        d[k] -= v[k];
                }
                observer->stemRangeWritten(i, difference, 0, position, n);
            }
        return juce::Result::ok();
    };

    if (observer != nullptr && !observerStarted)
        observer->separationStarted(wanted, length, sourceRate);
    observerStarted = true;

    const auto split = separator->separateFrom(length, firstSample, readAt, writeAt, &context.getCancelFlag(),
                                               [&status](double p) { status.setProgress(p); });
    separator.reset();
    if (split.failed())
        return split;

    // In order now: the same StemOutput as the in-order path, so the files are the same.
    context.setStatus("Writing stems");
    StemOutput output(formats, produced, nullptr, length, length);
    if (const auto opened = output.open(files, audioFile, sourceRate); opened.failed())
        return opened;

    std::vector<std::unique_ptr<io::SampleSpool::Reader>> readers;
    for (const auto& spool : stemSpools)
        readers.push_back(std::make_unique<io::SampleSpool::Reader>(spool));
    std::vector<juce::AudioBuffer<float>> blocks(produced.size(), juce::AudioBuffer<float>(2, blockSize));
    for (int at = 0; at < length;)
    {
        if (context.isCancelled())
            return core::Job::cancelledResult();
        const auto count = std::min(blockSize, length - at);
        for (size_t p = 0; p < readers.size(); ++p)
            readers[p]->read(at, blocks[p], 0, count);
        if (const auto written = output.write(blocks, 0, count); written.failed())
            return written;
        at += count;
    }
    return output.finish();
}

/** One go at a separation, from making the separator to committing the stem files. A failure that
    ai::ProviderFallbackSeparator::isRestartResult() asks for another go. */
juce::Result separateOnce(const StemSeparationRequest& request, const StemSeparationOptions& options,
                          const StemSeparationJob::CatalogueRun& run, const std::vector<ai::Stem>& wanted,
                          const std::vector<SeparatedStem>& files, SeparationStatus& status, bool& observerStarted,
                          core::JobContext& context)
{
    // The source is read block by block (twice when an instrumental is made from it), never decoded
    // into memory whole.
    io::AudioFormats formats;
    io::AudioStreamReader source(formats);
    if (const auto opened = source.open(request.audioFile); opened.failed())
        return opened;
    const auto length = source.getLength();
    const auto sourceRate = source.getSampleRate();

    // The catalogue's models report their own phases (GPU first, or loaded on the CPU).
    std::unique_ptr<ai::Separator> separator;
    if (options.makeSeparator)
        status.setPhase(ai::SeparationPhase::preparing, ai::ExecutionProvider::cpu);
    const auto made = options.makeSeparator
                          ? options.makeSeparator(request.quality, separator)
                          : StemSeparationJob::makeCatalogueSeparator(request.quality, separator, run);
    if (made.failed() || separator == nullptr)
        return made.failed() ? made : juce::Result::fail("Couldn't create the separator.");
    if (context.isCancelled())
        return core::Job::cancelledResult();
    if (options.makeSeparator)
        status.setPhase(ai::SeparationPhase::separating,
                        getProviderFromDescription(separator->getProviderDescription()));

    const auto produced = separator->getStems();
    for (const auto stem : wanted)
        if (std::find(produced.begin(), produced.end(), stem) == produced.end())
            return juce::Result::fail("This model can't separate " + ai::getStemName(stem) + " yet.");

    // To the model's rate and back, streamed.
    const auto modelRate = separator->getSampleRate();
    std::optional<dsp::SincResampler> toModel, fromModel;
    auto modelLength = length;
    if (!juce::approximatelyEqual(sourceRate, modelRate))
    {
        toModel.emplace(sourceRate, modelRate);
        fromModel.emplace(modelRate, sourceRate);
        const auto resampledLength = toModel->getOutputLength(length);
        if (!resampledLength.has_value() || !fromModel->getOutputLength(*resampledLength).has_value())
            return juce::Result::fail("Couldn't resample the audio for the separation model.");
        modelLength = *resampledLength;
    }

    // "Instant stems" from the playhead, where the separator can start anywhere and no resampling
    // stream has to run in order. Otherwise in order from the start.
    const auto firstSample =
        options.startSeconds > 0.0 && sourceRate > 0.0
            ? static_cast<int>(std::min(options.startSeconds * sourceRate, static_cast<double>(length)))
            : 0;
    if (firstSample > 0 && firstSample < length && !toModel.has_value() && separator->canSeparateFrom())
        return separateFromPlayhead(separator, formats, source, firstSample, produced, wanted, files, request.audioFile,
                                    options.observer.get(), observerStarted, status, context);

    StemOutput output(formats, produced, fromModel.has_value() ? &*fromModel : nullptr, modelLength, length);
    if (const auto opened = output.open(files, request.audioFile, sourceRate); opened.failed())
        return opened;
    if (options.observer != nullptr)
    {
        if (!observerStarted)
            options.observer->separationStarted(wanted, length, sourceRate);
        observerStarted = true;
        output.setObserver(options.observer.get());
    }
    ModelInput input(source, toModel.has_value() ? &*toModel : nullptr);

    // Ultra's pipeline only writes its stems when its last model is done: say which pass it is on,
    // and fill the previews with the first model's stems as a draft meanwhile (the final stems
    // replace it).
    std::unique_ptr<DraftOutput> draft;
    if (auto* pipeline = dynamic_cast<ai::StemPipeline*>(separator.get()))
    {
        if (options.observer != nullptr)
        {
            draft = std::make_unique<DraftOutput>(formats, wanted, request.audioFile,
                                                  fromModel.has_value() ? &*fromModel : nullptr, modelLength, length,
                                                  *options.observer);
            pipeline->setDraftWriter(
                [&draft](const std::vector<ai::Stem>& draftStems, const std::vector<juce::AudioBuffer<float>>& stems,
                         int startSample, int numSamples)
                { return draft->write(draftStems, stems, startSample, numSamples); });
        }
        pipeline->setMemberListener(
            [&status, &draft](int index, int count)
            {
                if (index > 0 && draft != nullptr)
                    draft->finish();
                status.setPass(index + 1, count);
            });
    }

    // Each stem goes to its file as soon as the separator has finished it, so only the separator's
    // window and a block or two of audio are in memory at once.
    const auto split = separator->separateStream(
        modelLength, [&input](juce::AudioBuffer<float>& dest, int destStart, int numSamples)
        { return input.read(dest, destStart, numSamples); },
        [&output](const std::vector<juce::AudioBuffer<float>>& stems, int startSample, int numSamples)
        { return output.write(stems, startSample, numSamples); }, &context.getCancelFlag(),
        [&status](double p) { status.setProgress(p); });

    // Let the model go (its ONNX Runtime session and Core ML compiled model) as soon as it is done.
    separator.reset();
    if (split.failed())
        return split;

    context.setStatus("Writing stems");
    return output.finish();
}
} // namespace

StemSeparationJob::StemSeparationJob(StemSeparationRequest r, std::function<void(StemSeparationResult)> finished)
    : StemSeparationJob(std::move(r), std::move(finished), {})
{
}

StemSeparationJob::StemSeparationJob(StemSeparationRequest r, std::function<void(StemSeparationResult)> finished,
                                     StemSeparationOptions o)
    : Job("Separating stems of " + r.audioFile.getFileName()),
      request(std::move(r)),
      onFinished(std::move(finished)),
      options(std::move(o))
{
}

juce::File StemSeparationJob::getDefaultCacheFolder()
{
    return io::AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory().getChildFile(
        "GEdit Studio Stems");
}

juce::String StemSeparationJob::getStemFileName(ai::Stem stem) { return ai::getStemName(stem).toLowerCase() + ".wav"; }

juce::Result StemSeparationJob::run(core::JobContext& context)
{
    auto result = separate(request, options, context);
    const auto status = result.result;
    if (onFinished)
        juce::MessageManager::callAsync([callback = onFinished, finished = std::move(result)] { callback(finished); });
    return status;
}

StemSeparationResult StemSeparationJob::separate(const StemSeparationRequest& request,
                                                 const StemSeparationOptions& options, core::JobContext& context)
{
    const auto fail = [&context](const juce::Result& r)
    { return StemSeparationResult{context.isCancelled() ? cancelledResult() : r, {}}; };

    auto wanted = request.stems;
    if (wanted.empty())
        wanted = {ai::Stem::vocals, ai::Stem::instrumental};

    // Cache folder: "<content hash>-<model id>".
    context.setStatus("Checking for cached stems");
    const auto hash = io::ContentHash::ofFile(request.audioFile);
    if (!hash.has_value())
        return fail(juce::Result::fail("Couldn't read " + request.audioFile.getFullPathName() + "."));

    auto modelId = options.modelId;
    if (!options.makeSeparator)
    {
        const auto models = ai::ModelCatalogue::getModelsFor(request.quality);
        if (models.empty())
            return fail(juce::Result::fail("No separation model is available for this quality."));
        modelId = models.front().id;
    }
    const auto root = options.cacheFolder == juce::File() ? getDefaultCacheFolder() : options.cacheFolder;
    const auto folder = root.getChildFile(hash->toString() + "-" + modelId);

    StemSeparationResult result;
    for (const auto stem : wanted)
        result.stems.push_back({stem, folder.getChildFile(getStemFileName(stem))});
    if (std::all_of(result.stems.begin(), result.stems.end(),
                    [](const SeparatedStem& s) { return s.file.existsAsFile(); }))
    {
        context.setProgress(1.0);
        return result;
    }

    // The track's length, for the speed shown while separating.
    context.setStatus("Reading");
    double trackSeconds = 0.0;
    {
        io::AudioFormats formats;
        io::AudioStreamReader source(formats);
        if (const auto opened = source.open(request.audioFile); opened.failed())
            return fail(opened);
        if (source.getSampleRate() > 0.0)
            trackSeconds = static_cast<double>(source.getLength()) / source.getSampleRate();
    }

    // GPU first, with no benchmark: each catalogue model goes to the GPU when it can and is checked
    // on its first real chunk (ai::ProviderFallbackSeparator). If a GPU fails part-way, after some of
    // its output went out, the whole separation starts again without it (it is marked bad, here and
    // in its decision file).
    SeparationStatus status(context, options.observer.get(), trackSeconds);
    CatalogueRun catalogueRun;
    catalogueRun.acceleration = options.acceleration;
    catalogueRun.accelerationCacheFolder = options.accelerationCacheFolder;
    catalogueRun.phaseChanged = [&status](ai::SeparationPhase phase, ai::ExecutionProvider provider)
    { status.setPhase(phase, provider); };
    catalogueRun.failed = std::make_shared<std::map<juce::String, std::vector<ai::ExecutionProvider>>>();
    catalogueRun.wanted = wanted;

    bool observerStarted = false;
    auto split = juce::Result::ok();
    for (int attempt = 1;; ++attempt)
    {
        split = separateOnce(request, options, catalogueRun, wanted, result.stems, status, observerStarted, context);
        if (split.wasOk() || context.isCancelled() || attempt >= maxAttempts ||
            !ai::ProviderFallbackSeparator::isRestartResult(split))
            break;
        DBG("Stem separation: starting again: " << split.getErrorMessage());
        if (options.observer != nullptr && observerStarted)
            options.observer->separationRestarted();
        context.setProgress(0.0);
    }
    if (split.failed())
        return fail(juce::Result::fail(ai::ProviderFallbackSeparator::getUserMessage(split)));

    context.setProgress(1.0);
    return result;
}

} // namespace gedit::engine
