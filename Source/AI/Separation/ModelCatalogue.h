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

#pragma once

#include "AI/Separation/MdxSeparator.h"
#include "AI/Stems.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <utility>
#include <vector>

namespace gedit::io
{
class ModelStore;
}

namespace gedit::ai
{

/** The separation models the app knows about: where to download them, how to check them and which
    settings they run with. Static data; every function may be called from any thread. */
struct ModelCatalogue
{
    /** The models a separation at `quality` needs, in the order they run. Today fast and ultra both use
        UVR's Kim_Vocal_2 MDX-Net model (vocals, with the instrumental as mix minus vocals). */
    static std::vector<ModelInfo> getModelsFor(StemQuality quality);

    /** True if `model` is in `store` with the expected size. (The hash is checked when it is
        downloaded, not on every call.) Any thread except the audio thread. */
    static bool isInstalled(const ModelInfo& model, const io::ModelStore& store);

    /** The MDX-Net settings of the model with id `modelId`, or nullopt if it isn't an MDX-Net model. */
    static std::optional<MdxParameters> getMdxParameters(const juce::String& modelId);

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
        here (and to getModelsFor(), so it is downloaded). Today ultra is Kim_Vocal_2 with TTA, and fast
        is Kim_Vocal_2 once (fast doesn't use a pipeline; this returns the same single member, TTA off). */
    static std::vector<PipelineMember> getPipelineFor(StemQuality quality);
};

} // namespace gedit::ai
