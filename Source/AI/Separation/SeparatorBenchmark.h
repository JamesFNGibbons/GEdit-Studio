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

#include "AI/InferenceSession.h"
#include "AI/ProviderSelector.h"
#include "AI/Stems.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>

namespace gedit::io
{
class AccelerationCache;
class ModelStore;
} // namespace gedit::io

namespace gedit::ai
{

/** Measures a catalogue separation model on each execution provider, for ai::ProviderSelector, and
    chooses the options a separation runs it with.

    A measurement creates the model's separator (ModelCatalogue::createSeparator) with
    ModelCatalogue::getInferenceOptions(model id, provider, Core ML cache), runs one chunk of
    deterministic noise through it (getBenchmarkLength() samples, one model call) after
    BenchmarkLimits::warmUpRuns untimed runs on a GPU provider, times it and records every output
    value. The process footprint (core::MemoryGuard::queryProcessFootprintBytes) is sampled every
    10 ms from just before creation to the end, and the peak growth reported. A GPU session that
    falls back to the CPU, or whose footprint is already over the budget once it is created (before
    anything runs), fails.

    Separation no longer runs this before separating (it goes GPU first and checks the first real
    chunk: ai::ProviderFallbackSeparator); the full benchmark stays for tools and diagnostics, with
    the machine's adaptive budget (FootprintBudget).

    Static only. Worker thread (inside a core::Job). */
struct SeparatorBenchmark
{
    /** Samples of mix the benchmark separates for the model with id `modelId`: as long as one model
        call takes (a RoFormer's chunk step, so ai::ChunkedRunner makes a single call; half an
        MDX-Net chunk), or 4 s for a model the catalogue doesn't know. Any thread. */
    static int getBenchmarkLength(const juce::String& modelId);

    /** A ProviderSelector::Measure for `model`. The model's bytes are read through `readModel` on the
        first measurement only (and kept until the function is destroyed), so a choice taken from the
        cache never reads the model. Worker thread. */
    static ProviderSelector::Measure makeMeasure(const ModelInfo& model,
                                                 std::function<juce::Result(juce::MemoryBlock&)> readModel,
                                                 const io::AccelerationCache& cache, const BenchmarkLimits& limits,
                                                 const std::atomic<bool>* cancel);

    /** Chooses where `model` (installed in `store`) runs, benchmarking it if needed
        (ProviderSelector::choose with ProviderSelector::Environment::forThisComputer() and the default
        BenchmarkLimits), and sets `options` to ModelCatalogue::getInferenceOptions() for that
        provider. `progress` is called only while a benchmark runs (first with 0). Returns
        core::Job::cancelledResult() if `cancel` becomes true, otherwise ok unless the decision
        couldn't be stored; `options` is always set. Worker thread. */
    static juce::Result chooseOptions(const ModelInfo& model, const io::ModelStore& store, AccelerationMode mode,
                                      const io::AccelerationCache& cache, const std::atomic<bool>* cancel,
                                      const ProviderSelector::Progress& progress, InferenceOptions& options,
                                      ProviderSelector::Choice& choice);

private:
    SeparatorBenchmark() = delete;
};

} // namespace gedit::ai
