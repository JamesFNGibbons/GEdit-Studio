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
#include "AI/Separation/Separator.h"
#include "AI/Stems.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::ai
{

/** What a separation is doing, for the UI. */
enum class SeparationPhase
{
    preparing, ///< a model's session is being created ("Preparing the GPU...")
    checking,  ///< a GPU's first chunk is running and will be checked ("Checking the GPU...")
    separating ///< separating, on a provider that is known to work
};

/** The cheap sanity check of a separator's first real output (GPU first: there is no CPU reference
    to compare with). The output is bad if any value isn't finite, if any stem carries more than
    maxEnergyRatio times the mix's energy over the same samples (plus a small floor, so a quiet mix
    isn't judged on rounding), or if the mix isn't silent but every stem is. A real separation never
    does any of these: its stems add up to about the mix. Static only. */
struct OutputCheck
{
    /** The most energy one stem may have, relative to the mix's: 4x is +6 dB. */
    static constexpr double maxEnergyRatio = 4.0;

    /** A mix whose mean square is below this (-60 dBFS) counts as silent, and a stem counts as
        silent when its mean square is below the mix's times this (60 dB quieter). Also the floor
        added to the energy limit. */
    static constexpr double silentMeanSquare = 1.0e-6;

    /** Checks `count` samples of every stem in `stems` from `stemStart` against `mix` from
        `mixStart` (all two-channel, or at least the same channel count). Returns an empty string if
        the output looks sound, otherwise why it doesn't ("Its output wasn't a number."). Any
        thread. */
    static juce::String check(const juce::AudioBuffer<float>& mix, int mixStart,
                              const std::vector<juce::AudioBuffer<float>>& stems, int stemStart, int count);

private:
    OutputCheck() = delete;
};

/** One model, GPU first: tries each provider of an order (ProviderSelector::getTryOrder: WebGPU, then
    Core ML, then the CPU) until one works, with no benchmark before separating.

    For each provider in turn, the first separateStream():
    1. creates the model's separator on it (`make`, SeparationPhase::preparing). A failure, or a GPU
       session that ONNX Runtime quietly put on the CPU, or one whose creation grew the process
       footprint past the budget, fails the provider;
    2. runs it (SeparationPhase::checking) and checks its first written block with OutputCheck
       against the same samples of the mix (and the footprint against the budget again) before
       anything is passed on. A bad block, or a failed run, fails the provider;
    3. once the first block is good the provider is settled (SeparationPhase::separating) and the
       rest of the run streams straight through.
    A failed provider is reported through Hooks::failed (the job records it in the decision file so
    it isn't tried again) and the next one is tried at once: the mix read so far is kept until the
    first block has passed, so the next provider replays it from the start and nothing was written.
    If a GPU provider fails after its output started going out (later in the run), the run can't be
    taken back: separateStream() returns a restart result (isRestartResult()), and the caller starts
    the whole separation again; the failed provider is recorded, so the next attempt skips it. The
    CPU, last, is never second-guessed: its failures are returned as they are, as are cancellation,
    core::MemoryGuard's low-memory failure, and failures of the caller's own reader or writer.

    Later separateStream() calls (an ai::StemPipeline's test-time augmentation passes) reuse the
    settled separator. Worker thread, one call at a time. */
class ProviderFallbackSeparator final : public Separator
{
public:
    /** Creates the model's separator on `provider`. Worker thread. */
    using Make = std::function<juce::Result(ExecutionProvider provider, std::unique_ptr<Separator>& separator)>;

    /** Who hears what happens; every member is optional. Called on the calling thread. */
    struct Hooks
    {
        std::function<void(SeparationPhase, ExecutionProvider)> phaseChanged;
        std::function<void(ExecutionProvider)> trying;    ///< before a GPU provider's session is created
        std::function<void(ExecutionProvider)> succeeded; ///< its first output passed the check
        std::function<void(ExecutionProvider, const juce::String& reason)> failed;
        /** A provider announced through `trying` was neither settled nor failed: the run was
            cancelled, ran short of memory, or the caller's reader or writer failed. */
        std::function<void(ExecutionProvider)> abandoned;

        /** The process footprint now (core::MemoryGuard::queryProcessFootprintBytes); empty or nullopt:
            the budget isn't checked. */
        std::function<std::optional<std::int64_t>()> footprint;
        /** How much the footprint may grow for a GPU session (FootprintBudget::forThisComputer),
            asked just before each GPU session is created; empty: no limit. */
        std::function<std::int64_t()> footprintBudget;
    };

    /** `order`: the providers to try (the CPU should be last). `modelId`, `sampleRate`, `stems`:
        what the made separators will be (checked when each is made). Any thread. */
    ProviderFallbackSeparator(std::vector<ExecutionProvider> orderToTry, Make makeOnProvider, Hooks hooksToUse,
                              juce::String id, double rate, std::vector<Stem> stemsMade);
    ~ProviderFallbackSeparator() override;

    /** True if `result` asks the caller to start the whole separation again (see the class notes). */
    static bool isRestartResult(const juce::Result& result);

    /** `result`'s message without the restart marker, for the user. */
    static juce::String getUserMessage(const juce::Result& result);

    /** The provider in use: the settled one, the one being tried, or the first of the order. */
    ExecutionProvider getProvider() const noexcept { return provider; }

    /** The providers that failed in this separator so far, in order. */
    const std::vector<ExecutionProvider>& getFailedProviders() const noexcept { return failedProviders; }

    juce::String getModelId() const override { return modelId; }
    double getSampleRate() const override { return sampleRate; }
    std::vector<Stem> getStems() const override { return producedStems; }
    juce::String getProviderDescription() const override;

    /** separateStream() over a buffer. */
    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>* cancel, const Progress& progress) override;

    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress& progress) override;

    /** As separateStream(), from `firstSample` (the made separator's separateFrom(); one that can't
        start there runs in order, which is still right). The mix can be read anywhere, so a
        provider that fails before its output went out is simply followed by the next, which reads
        the mix again; the first block written is checked against the same samples of the mix. */
    bool canSeparateFrom() const override { return true; }
    juce::Result separateFrom(int length, int firstSample, const MixRangeReader& readMix,
                              const StemRangeWriter& writeStems, const std::atomic<bool>* cancel,
                              const Progress& progress) override;

private:
    /** Step 1 for `candidate`: creates its separator into `made`. Returns ok with `made` set; ok with
        `made` null when the candidate failed and the next should be tried; or a failure to return
        at once. `overBudget` is set to the check of the footprint against this attempt's budget. */
    juce::Result makeOn(ExecutionProvider candidate, std::unique_ptr<Separator>& made,
                        std::function<juce::String()>& overBudget, const std::atomic<bool>* cancel);

    class Replay;

    juce::Result runSettled(int length, const MixReader& readMix, const StemWriter& writeStems,
                            const std::atomic<bool>* cancel, const Progress& progress);
    void phase(SeparationPhase phaseNow, ExecutionProvider on) const;
    void fail(ExecutionProvider which, const juce::String& reason);
    std::optional<std::int64_t> queryFootprint() const;

    const std::vector<ExecutionProvider> order;
    const Make make;
    const Hooks hooks;
    const juce::String modelId;
    const double sampleRate;
    const std::vector<Stem> producedStems;

    std::unique_ptr<Separator> settled; // the separator in use once its first output passed
    ExecutionProvider provider = ExecutionProvider::cpu;
    std::vector<ExecutionProvider> failedProviders;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProviderFallbackSeparator)
};

} // namespace gedit::ai
