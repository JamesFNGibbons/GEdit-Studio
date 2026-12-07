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

#include "Engine/StemSeparationJob.h"

#include "AI/Separation/MdxSeparator.h"
#include "AI/Separation/ModelCatalogue.h"
#include "AI/Separation/StemPipeline.h"
#include "DSP/Resampling/SincResampler.h"
#include "IO/AppSettings.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"
#include "IO/ContentHash.h"
#include "IO/ModelStore.h"

#include <juce_events/juce_events.h>

#include <algorithm>

namespace gedit::engine
{

namespace
{
/** Loads one catalogue model from `store` as a separator. */
juce::Result loadCatalogueModel(const ai::ModelInfo& model, const io::ModelStore& store,
                                std::unique_ptr<ai::Separator>& separator)
{
    if (!ai::ModelCatalogue::isInstalled(model, store))
        return juce::Result::fail("The " + model.displayName + " model isn't installed yet.");

    const auto parameters = ai::ModelCatalogue::getMdxParameters(model.id);
    if (!parameters.has_value())
        return juce::Result::fail("The " + model.displayName + " model can't be run yet.");

    juce::MemoryBlock bytes;
    if (const auto read = store.read(model.fileName, bytes); read.failed())
        return read;

    std::unique_ptr<ai::MdxSeparator> mdx;
    if (const auto created = ai::MdxSeparator::create(bytes, *parameters, {}, mdx); created.failed())
        return created;
    separator = std::move(mdx);
    return juce::Result::ok();
}
} // namespace

juce::Result StemSeparationJob::makeCatalogueSeparator(ai::StemQuality quality,
                                                       std::unique_ptr<ai::Separator>& separator)
{
    const auto pipeline = ai::ModelCatalogue::getPipelineFor(quality);
    if (pipeline.empty())
        return juce::Result::fail("No separation model is available for this quality.");

    const io::ModelStore store;
    if (quality == ai::StemQuality::fast)
        return loadCatalogueModel(pipeline.front().model, store, separator);

    // Ultra: every catalogue member, with its TTA and weights, in an ai::StemPipeline.
    std::vector<ai::StemPipeline::Member> members;
    for (const auto& spec : pipeline)
    {
        ai::StemPipeline::Member member;
        if (const auto loaded = loadCatalogueModel(spec.model, store, member.separator); loaded.failed())
            return loaded;
        member.testTimeAugmentation = spec.testTimeAugmentation;
        member.weights = spec.weights;
        members.push_back(std::move(member));
    }
    separator = std::make_unique<ai::StemPipeline>(std::move(members));
    return juce::Result::ok();
}

namespace
{
/** `buffer` resampled from `from` to `to` and cut or zero-padded to exactly `length` samples. */
bool resampleTo(const juce::AudioBuffer<float>& buffer, double from, double to, int length,
                juce::AudioBuffer<float>& out, const std::atomic<bool>* cancel)
{
    if (juce::approximatelyEqual(from, to))
        out.makeCopyOf(buffer);
    else if (!dsp::SincResampler::resample(buffer, from, to, out, cancel))
        return false;

    const auto available = out.getNumSamples();
    out.setSize(out.getNumChannels(), length, true, true, false);
    if (available < length)
        out.clear(available, length - available);
    return true;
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

    // Decode at the file's own rate.
    context.setStatus("Reading");
    io::AudioFormats formats;
    io::DecodedAudio audio;
    if (const auto decoded = io::AudioDecoder(formats).decode(request.audioFile, 0.0, audio, cancel,
                                                              [&context](double p) { context.setProgress(0.05 * p); });
        decoded.failed())
        return fail(decoded);
    const auto length = audio.buffer.getNumSamples();

    context.setStatus("Loading the separation model");
    std::unique_ptr<ai::Separator> separator;
    const auto& factory = options.makeSeparator ? options.makeSeparator
                                                : StemSeparationOptions::SeparatorFactory(&makeCatalogueSeparator);
    if (const auto made = factory(request.quality, separator); made.failed() || separator == nullptr)
        return fail(made.failed() ? made : juce::Result::fail("Couldn't create the separator."));
    if (context.isCancelled())
        return fail(cancelledResult());

    const auto produced = separator->getStems();
    for (const auto stem : wanted)
        if (std::find(produced.begin(), produced.end(), stem) == produced.end())
            return fail(juce::Result::fail("This model can't separate " + ai::getStemName(stem) + " yet."));

    // To the model's rate.
    context.setStatus("Resampling");
    juce::AudioBuffer<float> mix;
    const auto modelRate = separator->getSampleRate();
    if (juce::approximatelyEqual(audio.sampleRate, modelRate))
        mix.makeCopyOf(audio.buffer);
    else if (!dsp::SincResampler::resample(audio.buffer, audio.sampleRate, modelRate, mix, cancel))
        return fail(juce::Result::fail("Couldn't resample the audio for the separation model."));
    context.setProgress(0.08);

    context.setStatus("Separating stems (" + separator->getProviderDescription() + ")");
    std::vector<juce::AudioBuffer<float>> separated;
    if (const auto split =
            separator->separate(mix, separated, cancel, [&context](double p) { context.setProgress(0.08 + 0.84 * p); });
        split.failed())
        return fail(split);
    if (separated.size() != produced.size())
        return fail(juce::Result::fail("The separator returned the wrong number of stems."));
    mix = {};

    // Back to the source's rate and length. With both vocals and instrumental, the instrumental is
    // the source minus the vocals, so the pair nulls exactly against the decoded source.
    context.setStatus("Writing stems");
    const auto indexOf = [&produced](ai::Stem stem)
    { return static_cast<size_t>(std::find(produced.begin(), produced.end(), stem) - produced.begin()); };
    const bool complementary =
        indexOf(ai::Stem::vocals) < produced.size() && indexOf(ai::Stem::instrumental) < produced.size();

    juce::AudioBuffer<float> vocalsAtSourceRate;
    if (complementary && !resampleTo(separated[indexOf(ai::Stem::vocals)], modelRate, audio.sampleRate, length,
                                     vocalsAtSourceRate, cancel))
        return fail(juce::Result::fail("Couldn't resample the stems."));

    io::AudioExportSettings settings;
    settings.format = io::AudioExportSettings::Format::wav;
    settings.bitDepth = 32;
    const io::AudioFileWriter writer(formats);

    for (size_t i = 0; i < result.stems.size(); ++i)
    {
        const auto stem = result.stems[i].stem;
        juce::AudioBuffer<float> out;
        if (complementary && stem == ai::Stem::vocals)
            out.makeCopyOf(vocalsAtSourceRate);
        else if (complementary && stem == ai::Stem::instrumental)
        {
            out.makeCopyOf(audio.buffer);
            for (int c = 0; c < out.getNumChannels(); ++c)
                out.addFrom(c, 0, vocalsAtSourceRate, c, 0, length, -1.0f);
        }
        else if (!resampleTo(separated[indexOf(stem)], modelRate, audio.sampleRate, length, out, cancel))
            return fail(juce::Result::fail("Couldn't resample the stems."));

        if (const auto written = writer.write(out, audio.sampleRate, settings, result.stems[i].file, cancel);
            written.failed())
            return fail(written);
        context.setProgress(0.92 + 0.08 * static_cast<double>(i + 1) / static_cast<double>(result.stems.size()));
    }

    return result;
}

} // namespace gedit::engine
