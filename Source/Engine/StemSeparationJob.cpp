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
#include "AI/Separation/SeparatorBenchmark.h"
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

#include <juce_events/juce_events.h>

#include <algorithm>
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

/** The options `optionsByModel` gives `modelId`, or the catalogue's. */
ai::InferenceOptions getOptions(const juce::String& modelId,
                                const StemSeparationJob::InferenceOptionsByModel& optionsByModel)
{
    if (const auto found = optionsByModel.find(modelId); found != optionsByModel.end())
        return found->second;
    return ai::ModelCatalogue::getInferenceOptions(modelId);
}

/** Loads one catalogue model from `store` as a separator, with `options`. Checks core::MemoryGuard
    first, so a large model isn't read into memory the computer doesn't have. */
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

/** "CPU", "CoreML" or "WebGPU": where `options` run a model, for logs before it is loaded. */
juce::String describeProvider(const ai::InferenceOptions& options)
{
    return options.preferredProvider == ai::ExecutionProvider::cpu
               ? juce::String("CPU")
               : juce::String(ai::getExecutionProviderName(options.preferredProvider));
}

/** The status shown while models are benchmarked. */
juce::String getOptimisingStatus()
{
    return juce::String(juce::CharPointer_UTF8("Optimising Separation for this Mac\xe2\x80\xa6"));
}
} // namespace

juce::Result StemSeparationJob::makeCatalogueSeparator(ai::StemQuality quality,
                                                       std::unique_ptr<ai::Separator>& separator)
{
    return makeCatalogueSeparator(quality, separator, {});
}

juce::Result StemSeparationJob::chooseProviders(ai::StemQuality quality, ai::AccelerationMode mode,
                                                const juce::File& cacheFolder, core::JobContext& context,
                                                InferenceOptionsByModel& optionsByModel)
{
    optionsByModel.clear();
    if (mode == ai::AccelerationMode::cpuOnly || !ai::isGpuAccelerationAvailable())
        return juce::Result::ok();

    const io::ModelStore store;
    const io::AccelerationCache cache(cacheFolder == juce::File() ? io::AccelerationCache::getDefaultFolder()
                                                                  : cacheFolder);
    const auto pipeline = ai::ModelCatalogue::getPipelineFor(quality);
    const auto count = static_cast<double>(pipeline.size());

    for (size_t index = 0; index < pipeline.size(); ++index)
    {
        const auto& model = pipeline[index].model;
        if (optionsByModel.count(model.id) > 0 || !ai::ModelCatalogue::isInstalled(model, store))
            continue;

        const auto progress = [&context, index, count](double proportion)
        {
            if (proportion <= 0.0)
                context.setStatus(getOptimisingStatus());
            context.setProgress((static_cast<double>(index) + proportion) / count);
        };

        ai::InferenceOptions options;
        ai::ProviderSelector::Choice choice;
        const auto chosen = ai::SeparatorBenchmark::chooseOptions(model, store, mode, cache, &context.getCancelFlag(),
                                                                  progress, options, choice);
        if (core::Job::isCancelledResult(chosen))
            return chosen;
        // A decision that couldn't be stored (chosen.failed()) still stands for this run; the
        // benchmark simply runs again next time.
        optionsByModel[model.id] = options;
    }
    return juce::Result::ok();
}

juce::Result StemSeparationJob::makeCatalogueSeparator(ai::StemQuality quality,
                                                       std::unique_ptr<ai::Separator>& separator,
                                                       const InferenceOptionsByModel& optionsByModel)
{
    separator.reset();

    const auto pipeline = ai::ModelCatalogue::getPipelineFor(quality);
    if (pipeline.empty())
        return juce::Result::fail("No separation model is available for this quality.");

    // Every model must be installed before any is loaded.
    const io::ModelStore store;
    for (const auto& spec : pipeline)
        if (!ai::ModelCatalogue::isInstalled(spec.model, store))
            return notInstalled(spec.model);

    // Fast and balanced: their single model, run straight (it makes the instrumental itself).
    if (quality != ai::StemQuality::ultra)
    {
        const auto& model = pipeline.front().model;
        return loadCatalogueModel(model, store, getOptions(model.id, optionsByModel), separator);
    }

    // Ultra: every catalogue member, with its TTA and weights, in an ai::StemPipeline. Each member is
    // a factory, so its model is loaded just before its passes and released before the next one is
    // loaded: one large model in memory at a time.
    std::vector<ai::StemPipeline::Member> members;
    for (const auto& spec : pipeline)
    {
        ai::StemPipeline::Member member;
        if (const auto described = ai::ModelCatalogue::describeModel(spec.model, member.sampleRate, member.stems);
            described.failed())
            return described;
        const auto modelOptions = getOptions(spec.model.id, optionsByModel);
        member.modelId = spec.model.id;
        member.providerDescription = describeProvider(modelOptions);
        member.testTimeAugmentation = spec.testTimeAugmentation;
        member.weights = spec.weights;
        member.factory = [model = spec.model, modelOptions](juce::Result& error) -> std::unique_ptr<ai::Separator>
        {
            const io::ModelStore modelStore;
            std::unique_ptr<ai::Separator> made;
            error = loadCatalogueModel(model, modelStore, modelOptions, made);
            return made;
        };
        members.push_back(std::move(member));
    }
    separator = std::make_unique<ai::StemPipeline>(std::move(members));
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
    const auto* cancel = &context.getCancelFlag();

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

    // The source is read block by block (twice when an instrumental is made from it), never decoded
    // into memory whole.
    context.setStatus("Reading");
    io::AudioFormats formats;
    io::AudioStreamReader source(formats);
    if (const auto opened = source.open(request.audioFile); opened.failed())
        return fail(opened);
    const auto length = source.getLength();
    const auto sourceRate = source.getSampleRate();

    // The catalogue's models: where each runs, benchmarking any that haven't been yet (only when
    // GPU acceleration is available and allowed).
    InferenceOptionsByModel optionsByModel;
    if (!options.makeSeparator)
    {
        if (const auto chosen = chooseProviders(request.quality, options.acceleration, options.accelerationCacheFolder,
                                                context, optionsByModel);
            chosen.failed())
            return fail(chosen);
        context.setProgress(0.0);
    }

    context.setStatus("Loading the separation model");
    std::unique_ptr<ai::Separator> separator;
    const auto made = options.makeSeparator ? options.makeSeparator(request.quality, separator)
                                            : makeCatalogueSeparator(request.quality, separator, optionsByModel);
    if (made.failed() || separator == nullptr)
        return fail(made.failed() ? made : juce::Result::fail("Couldn't create the separator."));
    if (context.isCancelled())
        return fail(cancelledResult());

    const auto produced = separator->getStems();
    for (const auto stem : wanted)
        if (std::find(produced.begin(), produced.end(), stem) == produced.end())
            return fail(juce::Result::fail("This model can't separate " + ai::getStemName(stem) + " yet."));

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
            return fail(juce::Result::fail("Couldn't resample the audio for the separation model."));
        modelLength = *resampledLength;
    }

    StemOutput output(formats, produced, fromModel.has_value() ? &*fromModel : nullptr, modelLength, length);
    if (const auto opened = output.open(result.stems, request.audioFile, sourceRate); opened.failed())
        return fail(opened);
    if (options.observer != nullptr)
    {
        options.observer->separationStarted(wanted, length, sourceRate);
        output.setObserver(options.observer.get());
    }
    ModelInput input(source, toModel.has_value() ? &*toModel : nullptr);

    // Each stem goes to its file as soon as the separator has finished it, so only the separator's
    // window and a block or two of audio are in memory at once.
    context.setStatus("Separating stems (" + separator->getProviderDescription() + ")");
    const auto split = separator->separateStream(
        modelLength, [&input](juce::AudioBuffer<float>& dest, int destStart, int numSamples)
        { return input.read(dest, destStart, numSamples); },
        [&output](const std::vector<juce::AudioBuffer<float>>& stems, int startSample, int numSamples)
        { return output.write(stems, startSample, numSamples); }, cancel,
        [&context](double p) { context.setProgress(0.02 + 0.96 * p); });

    // Let the model go (its ONNX Runtime session and Core ML compiled model) as soon as it is done.
    separator.reset();
    if (split.failed())
        return fail(split);

    context.setStatus("Writing stems");
    if (const auto finished = output.finish(); finished.failed())
        return fail(finished);

    context.setProgress(1.0);
    return result;
}

} // namespace gedit::engine
