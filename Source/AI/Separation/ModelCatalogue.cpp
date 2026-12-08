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

#include "AI/Separation/ModelCatalogue.h"

#include "IO/ModelStore.h"

#include <algorithm>

namespace gedit::ai
{

namespace
{
const juce::String kimVocal2Id = "mdx-kim-vocal-2";
const juce::String bsRoFormerSwId = "bs-roformer-sw";
const juce::String bsRoFormerAnvuewId = "bs-roformer-anvuew";
const juce::String melBandRoFormerKimId = "melband-roformer-kim";
const juce::String htDemucsId = "htdemucs";
const juce::String scnetXlId = "scnet-xl-wide-v5";

// Unblend's ONNX exports on Hugging Face, pinned to a revision. sha256 and sizes are the LFS oid and
// size from https://huggingface.co/api/models/Ryan5453/unblend/tree/<revision>.
const juce::String unblendRevision = "30b749fd691312b1e4b3f8fe79df0b51cde836cd";
const juce::String unblendAnvuewRevision = "cb52c19b7a9e03040296f220d1eae78115697e5a";

juce::String unblendUrl(const juce::String& revision, const juce::String& fileName)
{
    return "https://huggingface.co/Ryan5453/unblend/resolve/" + revision + "/" + fileName;
}

ModelInfo makeUnblendModel(const juce::String& id, const juce::String& displayName, const juce::String& fileName,
                           const juce::String& revision, const juce::String& sha256, juce::int64 sizeBytes)
{
    ModelInfo info;
    info.id = id;
    info.displayName = displayName;
    info.fileName = fileName;
    info.url = unblendUrl(revision, fileName);
    info.sha256 = sha256;
    info.sizeBytes = sizeBytes;
    return info;
}

void setError(juce::Result* error, const juce::Result& result)
{
    if (error != nullptr)
        *error = result;
}
} // namespace

ModelInfo ModelCatalogue::getSixStemModel()
{
    return makeUnblendModel(bsRoFormerSwId, "BS-RoFormer SW (6 stems)", "bs_roformer_sw_fp16.onnx", unblendRevision,
                            "560ef7646b40c0ed4ae958caacba4fcdc17f08649f8fd56034e5895a7e26ecae", 351215164);
}

ModelInfo ModelCatalogue::getHtDemucs()
{
    return makeUnblendModel(htDemucsId, "HT Demucs (4 stems)", "htdemucs_fp16.onnx", unblendRevision,
                            "742a4f8594a48d6306da303b8b2dd8be2b54389b88557db034408b436effd775", 85034606);
}

ModelInfo ModelCatalogue::getScnetXl()
{
    return makeUnblendModel(scnetXlId, "SCNet XL (4 stems)", "scnet_xl_wide_v5_fp16.onnx", unblendRevision,
                            "d97f0e7d945bfa46a32dca5b3dcd231003ff7f14fc9ab676637e4adab77b91c7", 114857118);
}

ModelInfo ModelCatalogue::getBsRoFormerAnvuew()
{
    return makeUnblendModel(bsRoFormerAnvuewId, "BS-RoFormer anvuew (vocals)", "bs_roformer_anvuew_fp16.onnx",
                            unblendAnvuewRevision, "71d3826eb75b1dc62cf2a45a33e017bb065e77e0607a38aabec9c77cf2488da3",
                            103952539);
}

ModelInfo ModelCatalogue::getMelBandRoFormerKim()
{
    return makeUnblendModel(melBandRoFormerKimId, "Mel-Band RoFormer Kim (vocals)", "melband_roformer_kim_fp16.onnx",
                            unblendRevision, "7600639eee90a7e2732b71af90618defac0cacaca5ddfed7b783babfdf8474bf",
                            473549669);
}

std::vector<EnsembleMember> ModelCatalogue::getUltraVocalMembers()
{
    return {{getBsRoFormerAnvuew(), 0.5f}, {getMelBandRoFormerKim(), 0.5f}};
}

std::vector<ModelInfo> ModelCatalogue::getAllModels()
{
    return {getSixStemModel(), getBsRoFormerAnvuew(), getMelBandRoFormerKim(),
            getHtDemucs(),     getScnetXl(),          getKimVocal2()};
}

std::optional<ModelInfo> ModelCatalogue::findModel(const juce::String& modelId)
{
    for (auto& model : getAllModels())
        if (model.id == modelId)
            return model;
    return std::nullopt;
}

std::optional<RoFormerParameters> ModelCatalogue::getRoFormerParameters(const juce::String& modelId)
{
    // Fallbacks matching each file's metadata_props (Unblend's unblend/metadata.yaml and onnx.md):
    // centered, unnormalized Hann STFT; n_fft 2048; 44.1 kHz stereo.
    RoFormerParameters p;
    p.modelId = modelId;
    p.fftSize = 2048;
    p.winLength = 2048;
    p.normalized = false;
    p.numChannels = 2;
    p.numOverlap = 2;

    // Chunking, per model: Unblend's reference (unblend/apply.py) splits with split_overlap 0.25 (a
    // step of three quarters of a chunk) and its triangular weight. MSST's usual num_overlap 2 (a
    // step of half a chunk) runs about a third more chunks for the same track, and the time is
    // almost all in the chunks.
    if (modelId == bsRoFormerSwId)
    {
        p.hopSize = 512;
        p.segmentSamples = 588800;
        p.sources = {"bass", "drums", "other", "vocals", "guitar", "piano"};
        p.numStems = 6;
        p.outputComplement = false;
        p.splitOverlap = 0.25; // step 441600
        p.chunkWindow = ChunkWindow::triangular;
        return p;
    }
    if (modelId == bsRoFormerAnvuewId)
    {
        p.hopSize = 512;
        p.segmentSamples = 960000;
        p.sources = {"vocals", "other"};
        p.numStems = 1;
        p.outputComplement = true;
        p.splitOverlap = 0.25; // step 720000
        p.chunkWindow = ChunkWindow::triangular;
        return p;
    }
    if (modelId == melBandRoFormerKimId)
    {
        p.hopSize = 441;
        p.segmentSamples = 352800;
        p.sources = {"vocals", "other"};
        p.numStems = 1;
        p.outputComplement = true;
        p.splitOverlap = 0.25; // step 264600
        p.chunkWindow = ChunkWindow::triangular;
        return p;
    }
    return std::nullopt;
}

std::optional<SpectrogramModelParameters> ModelCatalogue::getSpectrogramParameters(const juce::String& modelId)
{
    // Fallbacks matching each file's metadata_props (Unblend's unblend/metadata.yaml and onnx.md, and
    // web/unblend/src/constants.ts): n_fft 4096, hop 1024, normalised STFT, 44.1 kHz stereo, the four
    // MUSDB stems in Demucs' order, chunks overlapping by a quarter (split_overlap 0.25).
    SpectrogramModelParameters p;
    p.modelId = modelId;
    p.fftSize = 4096;
    p.hopSize = 1024;
    p.winLength = 4096;
    p.normalized = true;
    p.numChannels = 2;
    p.sources = {"drums", "bass", "other", "vocals"};
    p.numStems = 4;
    p.splitOverlap = 0.25;
    p.addInstrumental = true;

    if (modelId == htDemucsId)
    {
        p.family = SpectrogramFamily::htDemucs;
        p.window = dsp::StftWindow::hann;
        p.segmentSamples = 343980; // 7.8 s; le = 336 frames of 2048 bins
        p.trackNormalization = true;
        return p;
    }
    if (modelId == scnetXlId)
    {
        p.family = SpectrogramFamily::scnet;
        p.window = dsp::StftWindow::rectangular; // plain SCNet: stft_window "none"
        p.segmentSamples = 485100;               // + 1300 zeros = 486400: 476 frames of 2049 bins
        p.trackNormalization = false;
        return p;
    }
    return std::nullopt;
}

bool ModelCatalogue::canUseGpu(const juce::String& modelId)
{
    // SCNet's dual-path trunk is LSTMs: slow on WebGPU and not supported by Core ML's MLProgram, so
    // SCNet XL stays on the CPU for now (revisit with a GPU-friendly export).
    return modelId != scnetXlId;
}

InferenceOptions ModelCatalogue::getInferenceOptions(const juce::String& modelId)
{
    if (getRoFormerParameters(modelId).has_value() || getSpectrogramParameters(modelId).has_value())
        return InferenceOptions::forLargeCpuModel();
    return {};
}

InferenceOptions ModelCatalogue::getInferenceOptions(const juce::String& modelId, ExecutionProvider provider,
                                                     const juce::File& coreMLCacheFolder)
{
    if (provider == ExecutionProvider::cpu || !canUseGpu(modelId))
        return getInferenceOptions(modelId);
    return InferenceOptions::forLargeGpuModel(provider, coreMLCacheFolder);
}

juce::Result ModelCatalogue::describeModel(const ModelInfo& model, double& sampleRate, std::vector<Stem>& stems)
{
    stems.clear();
    // Every separator runs at 44.1 kHz (MdxSeparator, RoFormerSeparator, SpectrogramSeparator).
    sampleRate = 44100.0;

    if (const auto mdx = getMdxParameters(model.id))
    {
        const auto other = mdx->primaryStem == Stem::vocals ? Stem::instrumental : Stem::vocals;
        stems = {mdx->primaryStem, other};
        return juce::Result::ok();
    }

    if (const auto roformer = getRoFormerParameters(model.id))
        return roformer->getStems(stems);

    if (const auto spectrogram = getSpectrogramParameters(model.id))
        return spectrogram->getStems(stems);

    return juce::Result::fail("The " + model.displayName + " model can't be run yet.");
}

std::unique_ptr<Separator> ModelCatalogue::createSeparator(const ModelInfo& model, const juce::MemoryBlock& bytes,
                                                           const std::optional<InferenceOptions>& requestedOptions,
                                                           juce::Result* error)
{
    setError(error, juce::Result::ok());
    const auto options = requestedOptions.value_or(getInferenceOptions(model.id));

    if (const auto mdx = getMdxParameters(model.id))
    {
        std::unique_ptr<MdxSeparator> separator;
        if (const auto created = MdxSeparator::create(bytes, *mdx, options, separator); created.failed())
        {
            setError(error, created);
            return nullptr;
        }
        return separator;
    }

    if (const auto roformer = getRoFormerParameters(model.id))
    {
        std::unique_ptr<RoFormerSeparator> separator;
        if (const auto created = RoFormerSeparator::create(bytes, *roformer, options, separator); created.failed())
        {
            setError(error, created);
            return nullptr;
        }
        return separator;
    }

    if (const auto spectrogram = getSpectrogramParameters(model.id))
    {
        std::unique_ptr<SpectrogramSeparator> separator;
        if (const auto created = SpectrogramSeparator::create(bytes, *spectrogram, options, separator);
            created.failed())
        {
            setError(error, created);
            return nullptr;
        }
        return separator;
    }

    setError(error, juce::Result::fail("The " + model.displayName + " model can't be run yet."));
    return nullptr;
}

std::unique_ptr<Separator> ModelCatalogue::createSeparator(const ModelInfo& model, const io::ModelStore& store,
                                                           const std::optional<InferenceOptions>& options,
                                                           juce::Result* error)
{
    juce::MemoryBlock bytes;
    if (const auto read = store.read(model.fileName, bytes); read.failed())
    {
        setError(error, read);
        return nullptr;
    }
    return createSeparator(model, bytes, options, error);
}

ModelInfo ModelCatalogue::getKimVocal2()
{
    ModelInfo info;
    info.id = kimVocal2Id;
    info.displayName = "MDX-Net Kim Vocal 2";
    info.fileName = "Kim_Vocal_2.onnx";
    info.url = "https://github.com/TRvlvr/model_repo/releases/download/all_public_uvr_models/Kim_Vocal_2.onnx";
    info.sha256 = "ce74ef3b6a6024ce44211a07be9cf8bc6d87728cc852a68ab34eb8e58cde9c8b";
    info.sizeBytes = 66759214;
    return info;
}

std::vector<ModelInfo> ModelCatalogue::getModelsFor(StemQuality quality)
{
    switch (quality)
    {
        case StemQuality::fast: return {getHtDemucs()};
        case StemQuality::balanced: return {getScnetXl()};
        case StemQuality::ultra: return {getSixStemModel(), getBsRoFormerAnvuew(), getMelBandRoFormerKim()};
    }
    return {};
}

std::vector<ModelCatalogue::PipelineMember> ModelCatalogue::getPipelineFor(StemQuality quality)
{
    switch (quality)
    {
        case StemQuality::fast: return {PipelineMember{getHtDemucs(), false, {}}};
        case StemQuality::balanced: return {PipelineMember{getScnetXl(), false, {}}};
        case StemQuality::ultra:
        {
            // BS-RoFormer SW gives drums, bass, guitar, piano and other; its own vocals are left out so the
            // vocal stem (and the instrumental) come from the anvuew + Kim vocal ensemble. Test-time
            // augmentation is off for now: it would triple the time of three large models.
            std::vector<PipelineMember> members{PipelineMember{getSixStemModel(), false, {{Stem::vocals, 0.0f}}}};
            for (const auto& vocal : getUltraVocalMembers())
                members.push_back(PipelineMember{
                    vocal.model, false, {{Stem::vocals, vocal.weight}, {Stem::instrumental, vocal.weight}}});
            return members;
        }
    }
    return {};
}

std::vector<ModelCatalogue::PipelineMember> ModelCatalogue::getPipelineFor(StemQuality quality,
                                                                           const std::vector<Stem>& wanted)
{
    auto members = getPipelineFor(quality);
    if (quality != StemQuality::ultra || wanted.empty())
        return members;

    const auto wants = [&wanted](Stem stem) { return std::find(wanted.begin(), wanted.end(), stem) != wanted.end(); };
    const bool needsSixStem =
        wants(Stem::drums) || wants(Stem::bass) || wants(Stem::other) || wants(Stem::guitar) || wants(Stem::piano);
    const bool needsVocals = wants(Stem::vocals) || wants(Stem::instrumental);
    if (!needsSixStem && !needsVocals)
        return members; // nothing this pipeline knows: let it fail on what it can't make

    members.erase(std::remove_if(members.begin(), members.end(),
                                 [needsSixStem, needsVocals](const PipelineMember& member)
                                 { return member.model.id == bsRoFormerSwId ? !needsSixStem : !needsVocals; }),
                  members.end());
    return members;
}

juce::Result ModelCatalogue::describePipeline(const std::vector<PipelineMember>& members, std::vector<Stem>& stems)
{
    stems.clear();
    const auto has = [&stems](Stem stem) { return std::find(stems.begin(), stems.end(), stem) != stems.end(); };
    for (const auto& member : members)
    {
        double rate = 0.0;
        std::vector<Stem> made;
        if (const auto described = describeModel(member.model, rate, made); described.failed())
            return described;
        for (const auto stem : made)
        {
            float weight = 1.0f;
            for (const auto& [weighted, value] : member.weights)
                if (weighted == stem)
                    weight = value;
            if (weight > 0.0f && !has(stem))
                stems.push_back(stem);
        }
    }
    if (has(Stem::vocals) && !has(Stem::instrumental))
        stems.push_back(Stem::instrumental);
    return juce::Result::ok();
}

bool ModelCatalogue::isInstalled(const ModelInfo& model, const io::ModelStore& store)
{
    const auto file = store.getFile(model.fileName);
    return file.existsAsFile() && (model.sizeBytes <= 0 || file.getSize() == model.sizeBytes);
}

std::optional<MdxParameters> ModelCatalogue::getMdxParameters(const juce::String& modelId)
{
    if (modelId == kimVocal2Id)
    {
        // UVR mdx_model_data/model_data.json, entry 970b3f9492014d18fefeedfe4773cb42 (the MD5 of the
        // file's last 10,000 KiB): compensate 1.009, dim_f 3072, dim_t 2^8, n_fft 7680, vocals.
        MdxParameters p;
        p.modelId = kimVocal2Id;
        p.fftSize = 7680;
        p.hopSize = 1024;
        p.dimF = 3072;
        p.dimT = 256;
        p.compensate = 1.009f;
        p.primaryStem = Stem::vocals;
        return p;
    }
    return std::nullopt;
}

} // namespace gedit::ai
