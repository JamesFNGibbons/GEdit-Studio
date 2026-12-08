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
#include "AI/Separation/MdxSeparator.h"
#include "AI/Separation/RoFormerSeparator.h"
#include "AI/Separation/Separator.h"
#include "AI/Separation/SpectrogramSeparator.h"
#include "AI/Stems.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace gedit::io
{
class ModelStore;
}

namespace gedit::ai
{

/** One model of an ensemble and how much its output counts (the weights of one ensemble sum to 1). */
struct EnsembleMember
{
    ModelInfo model;
    float weight = 1.0f;
};

/** The separation models the app knows about: where to download them, how to check them and which
    settings they run with. Static data; every function may be called from any thread. */
struct ModelCatalogue
{
    /** The models a separation at `quality` needs, in the order they run.
        - ultra: BS-RoFormer SW (six stems), then BS-RoFormer anvuew and Mel-Band RoFormer Kim (the
          vocal ensemble, getUltraVocalMembers()).
        - balanced: SCNet XL alone (drums, bass, other, vocals).
        - fast: HT Demucs alone (drums, bass, other, vocals).
        UVR's MDX-Net Kim_Vocal_2 stays available (getKimVocal2(), getAllModels()) but is in none. */
    static std::vector<ModelInfo> getModelsFor(StemQuality quality);

    /** Every model the catalogue knows, for the model manager. */
    static std::vector<ModelInfo> getAllModels();

    /** The model with id `modelId`, or nullopt. */
    static std::optional<ModelInfo> findModel(const juce::String& modelId);

    /** True if `model` is in `store` with the expected size. (The hash is checked when it is
        downloaded, not on every call.) Any thread except the audio thread. */
    static bool isInstalled(const ModelInfo& model, const io::ModelStore& store);

    /** The MDX-Net settings of the model with id `modelId`, or nullopt if it isn't an MDX-Net model. */
    static std::optional<MdxParameters> getMdxParameters(const juce::String& modelId);

    /** The RoFormer settings of the model with id `modelId`, or nullopt if it isn't a RoFormer. These
        are fallbacks: the model's own metadata overrides them when it is loaded. The chunking
        (splitOverlap 0.25 with ChunkWindow::triangular, as Unblend runs them) isn't in the metadata,
        so it always comes from here. */
    static std::optional<RoFormerParameters> getRoFormerParameters(const juce::String& modelId);

    /** The HT Demucs or SCNet settings of the model with id `modelId`, or nullopt if it is neither.
        Fallbacks again: the model's metadata overrides them. */
    static std::optional<SpectrogramModelParameters> getSpectrogramParameters(const juce::String& modelId);

    /** False for models that must stay on the CPU whatever GPU is available: SCNet XL, whose LSTMs
        are slow on WebGPU and unsupported by Core ML's MLProgram. Any thread. */
    static bool canUseGpu(const juce::String& modelId);

    /** How the model with id `modelId` should run on the CPU. The RoFormers (hundreds of MB of fp16
        weights), HT Demucs and SCNet XL use InferenceOptions::forLargeCpuModel(): Core ML's compile of
        the 351 MB BS-RoFormer SW graph took minutes and gigabytes. Anything else (Kim_Vocal_2) gets the
        defaults: Core ML with a CPU fallback. Any thread. */
    static InferenceOptions getInferenceOptions(const juce::String& modelId);

    /** How the model with id `modelId` runs on `provider`, as ai::ProviderSelector chose it: the CPU,
        or a model that can't use the GPU (canUseGpu()), gives getInferenceOptions(modelId); a GPU
        provider gives
        InferenceOptions::forLargeGpuModel(provider, coreMLCacheFolder) (Core ML on the CPU and GPU
        only, compiled once into `coreMLCacheFolder`; WebGPU in NCHW without graph capture). Any
        thread. */
    static InferenceOptions getInferenceOptions(const juce::String& modelId, ExecutionProvider provider,
                                                const juce::File& coreMLCacheFolder);

    /** The sample rate and stems a separator for `model` would have, from the catalogue's settings
        (getRoFormerParameters(), getSpectrogramParameters(), getMdxParameters()) without loading it.
        Fails if the catalogue can't run `model`. Any thread. */
    static juce::Result describeModel(const ModelInfo& model, double& sampleRate, std::vector<Stem>& stems);

    /** Creates the separator for `model` from its file's bytes (MDX-Net, RoFormer, HT Demucs or SCNet, by
        id), with `options`, or getInferenceOptions(model.id) when none are given. Returns nullptr and sets
        `*error` (if given) when the model can't be loaded or isn't one the catalogue knows how to
        run. Worker thread. */
    static std::unique_ptr<Separator> createSeparator(const ModelInfo& model, const juce::MemoryBlock& bytes,
                                                      const std::optional<InferenceOptions>& options = std::nullopt,
                                                      juce::Result* error = nullptr);

    /** createSeparator() reading the model's file from `store`. Worker thread. */
    static std::unique_ptr<Separator> createSeparator(const ModelInfo& model, const io::ModelStore& store,
                                                      const std::optional<InferenceOptions>& options = std::nullopt,
                                                      juce::Result* error = nullptr);

    /** BS-RoFormer SW: bass, drums, other, vocals, guitar, piano (Unblend ONNX, fp16, 351 MB). */
    static ModelInfo getSixStemModel();

    /** HT Demucs: drums, bass, other, vocals (Unblend ONNX, fp16 weights, 85 MB). The fast quality. */
    static ModelInfo getHtDemucs();

    /** SCNet XL (wide v5): drums, bass, other, vocals (Unblend ONNX, fp16 weights, 115 MB). The
        balanced quality. */
    static ModelInfo getScnetXl();

    /** The ultra vocal ensemble: BS-RoFormer anvuew and Mel-Band RoFormer Kim, weighted equally. */
    static std::vector<EnsembleMember> getUltraVocalMembers();

    /** BS-RoFormer anvuew: vocals (Unblend ONNX, fp16, 104 MB). */
    static ModelInfo getBsRoFormerAnvuew();

    /** Mel-Band RoFormer Kim: vocals (Unblend ONNX, fp16, 474 MB). */
    static ModelInfo getMelBandRoFormerKim();

    /** UVR MDX-Net Kim_Vocal_2 (ONNX, 66.8 MB). */
    static ModelInfo getKimVocal2();

    /** One model of the ai::StemPipeline that StemQuality::ultra runs: which model, whether it runs with
        test-time augmentation, and its per-stem ensemble weights (unlisted stems weigh 1). */
    struct PipelineMember
    {
        ModelInfo model;
        bool testTimeAugmentation = false;
        std::vector<std::pair<Stem, float>> weights;
    };

    /** The members of the pipeline for `quality`, in the order they run. To add a model to ultra, add it
        here (and to getModelsFor(), so it is downloaded). Ultra is BS-RoFormer SW plus the vocal
        ensemble; fast (HT Demucs) and balanced (SCNet XL) are one member each and run without a pipeline. */
    static std::vector<PipelineMember> getPipelineFor(StemQuality quality);

    /** getPipelineFor() with only the members `wanted` needs (empty: every stem, all of them). For
        ultra: BS-RoFormer SW only when drums, bass, other, guitar or piano is wanted, and the vocal
        ensemble only when the vocals or the instrumental is (SW's vocals weigh 0, so they never
        need SW). So vocals and instrumental alone skip SW, and drums / bass / other alone skip the
        vocal models. No member runs with test-time augmentation. Fast and balanced ignore
        `wanted`. */
    static std::vector<PipelineMember> getPipelineFor(StemQuality quality, const std::vector<Stem>& wanted);

    /** The stems an ai::StemPipeline of `members` should write: every stem a member makes with a
        positive weight, in order of first appearance, plus the instrumental (mix - vocals) when
        the vocals are made and no member makes it. Fails as describeModel() does. Any thread. */
    static juce::Result describePipeline(const std::vector<PipelineMember>& members, std::vector<Stem>& stems);
};

} // namespace gedit::ai
