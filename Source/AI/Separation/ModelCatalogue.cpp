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

#include "AI/Separation/ModelCatalogue.h"

#include "IO/ModelStore.h"

namespace gedit::ai
{

namespace
{
const juce::String kimVocal2Id = "mdx-kim-vocal-2";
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
        case StemQuality::fast:
        case StemQuality::ultra: return {getKimVocal2()};
    }
    return {};
}

std::vector<ModelCatalogue::PipelineMember> ModelCatalogue::getPipelineFor(StemQuality quality)
{
    switch (quality)
    {
        case StemQuality::fast: return {PipelineMember{getKimVocal2(), false, {}}};
        case StemQuality::ultra:
            // More members go here, e.g. a 4-stem model with {{Stem::vocals, 0.0f}} to leave its vocals out.
            return {PipelineMember{getKimVocal2(), true, {}}};
    }
    return {};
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
