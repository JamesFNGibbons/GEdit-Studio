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
#include "AI/Stems.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace gedit::io
{
class AppSettings;
class AccelerationCache;
} // namespace gedit::io

namespace gedit::ai
{

/** Whether models may run on the GPU. */
enum class AccelerationMode
{
    automatic, ///< each model runs on the GPU when it can (checked on its first chunk), else the CPU
    cpuOnly    ///< every model runs on the CPU
};

/** The acceleration setting, persisted through io::AppSettings under "ai.acceleration" as
    "automatic" or "cpuOnly". Static only. */
struct AccelerationSettings
{
    static constexpr const char* key = "ai.acceleration";

    /** automatic when isGpuAccelerationAvailable(), otherwise cpuOnly. Any thread except the audio
        thread (it may load ONNX Runtime). */
    static AccelerationMode getDefault();

    /** The stored mode, or getDefault(). Always cpuOnly when GPU acceleration isn't available, whatever
        is stored. Message thread (io::AppSettings). */
    static AccelerationMode get(const io::AppSettings& settings);

    /** Stores `mode`. Message thread. */
    static void set(io::AppSettings& settings, AccelerationMode mode);

    /** "automatic" or "cpuOnly". Any thread. */
    static juce::String toString(AccelerationMode mode);

    /** The mode `text` names, or nullopt. Any thread. */
    static std::optional<AccelerationMode> fromString(const juce::String& text);
};

/** True on Apple Silicon (sysctl hw.optional.arm64 == 1). Any thread. */
bool isAppleSilicon();

/** True if `appleSilicon` and `availableProviders` (ONNX Runtime's names) include WebGPU or Core ML:
    the rule isGpuAccelerationAvailable() applies, separated out for tests. Any thread. */
bool isGpuAccelerationAvailable(bool appleSilicon, const juce::StringArray& availableProviders);

/** True if this computer can run models on the GPU: Apple Silicon, and the loaded ONNX Runtime has
    the WebGPU or the Core ML provider. When false the app offers no GPU options and runs everything
    on the CPU without benchmarking. Any thread except the audio thread (it may load ONNX Runtime). */
bool isGpuAccelerationAvailable();

/** The GPU providers worth benchmarking here, in the order they are tried: WebGPU, then Core ML, each
    only if ONNX Runtime has it. Empty when isGpuAccelerationAvailable() is false. Any thread except
    the audio thread. */
std::vector<ExecutionProvider> getGpuCandidates();

/** "GPU (WebGPU)", "GPU (Core ML)" or "CPU", for the UI. Any thread. */
juce::String getEngineName(ExecutionProvider provider);

/** "cpu", "coreml" or "webGpu": how a provider is written in a decision file. Any thread. */
juce::String toString(ExecutionProvider provider);

/** The provider toString() wrote as `text`, or nullopt. Any thread. */
std::optional<ExecutionProvider> executionProviderFromString(const juce::String& text);

/** How much the process footprint may grow for one model on the GPU. A fixed 3 GB rejected WebGPU
    for BS-RoFormer SW on a 16 GB M4 (it needs about 5.1 GB, and runs 3.3x faster than the CPU), so
    the budget adapts to the machine: the larger of minimumBytes and half of what the computer has
    left (physical memory less the app's current footprint), capped at maximumBytes.
    core::MemoryGuard (1.5 GB free system-wide) is still checked before every chunk, so the budget
    never pushes the computer into swap by itself. Static only. */
struct FootprintBudget
{
    static constexpr std::int64_t minimumBytes = std::int64_t{3} * 1024 * 1024 * 1024;
    static constexpr std::int64_t maximumBytes = std::int64_t{8} * 1024 * 1024 * 1024;

    /** max(minimumBytes, (physicalBytes - footprintBytes) / 2), capped at maximumBytes. An unknown
        physical size gives minimumBytes; an unknown footprint counts as 0. Any thread. */
    static std::int64_t compute(std::optional<std::int64_t> physicalBytes, std::optional<std::int64_t> footprintBytes);

    /** compute() for this computer now (juce::SystemStats' memory size and
        core::MemoryGuard::queryProcessFootprintBytes()). Any thread except the audio thread. */
    static std::int64_t forThisComputer();

private:
    FootprintBudget() = delete;
};

/** What the benchmark allows a GPU candidate. */
struct BenchmarkLimits
{
    /** The most the process footprint may grow while the candidate is created and run. */
    std::int64_t footprintBudgetBytes = FootprintBudget::minimumBytes;

    /** The defaults with FootprintBudget::forThisComputer() as the budget. */
    static BenchmarkLimits forThisComputer();

    /** The largest difference from the CPU's output allowed, as RMS(candidate - cpu) / RMS(cpu):
        0.1 is -20 dB, generous enough for fp16 arithmetic on the GPU and far below a broken result. */
    double tolerance = 0.1;

    /** Untimed runs of the chunk on a GPU candidate before the timed one, so one-time costs (shader
        compilation, first-use allocation) don't count against it: separation runs many chunks. */
    int warmUpRuns = 1;
};

/** One provider's run of the benchmark chunk. */
struct BenchmarkMeasurement
{
    ExecutionProvider provider = ExecutionProvider::cpu;

    /** Failed if the session couldn't be created (or fell back to the CPU) or the run failed. */
    juce::Result result = juce::Result::ok();

    /** The timed run, in seconds. */
    double seconds = 0.0;

    /** Peak process footprint growth over the starting point, while creating and running. */
    std::int64_t footprintGrowthBytes = 0;

    /** Every output value, flattened, to compare with the CPU's. */
    std::vector<float> output;
};

/** How one candidate did. */
struct CandidateResult
{
    ExecutionProvider provider = ExecutionProvider::cpu;
    bool accepted = false;
    double seconds = 0.0;
    std::int64_t footprintGrowthBytes = 0;
    double error = -1.0; ///< RMS difference from the CPU relative to the CPU's RMS; negative: not compared
    juce::String reason; ///< why it was rejected; empty when accepted
};

/** Where one model runs, as stored in its decision file: written by the GPU-first separation
    (ProviderSelector::recordTrying / recordSuccess / recordFailure) or by the full benchmark
    (ProviderSelector::choose). */
struct ProviderDecision
{
    /** Bumped when the way decisions are made changes enough that old ones should be redone.
        2: GPU first, checked on the first real chunk. Version 1 files (the up-front benchmark with a
        fixed 3 GB budget, which chose the CPU for BS-RoFormer SW only because WebGPU needed more
        memory than that) are ignored, so those models try the GPU again. */
    static constexpr int formatVersion = 2;

    ExecutionProvider provider = ExecutionProvider::cpu; ///< where the model runs
    juce::String runtimeVersion;                         ///< ONNX Runtime's version when it was decided
    std::vector<CandidateResult> candidates;             ///< every provider measured or tried, CPU included
    std::vector<ExecutionProvider> badProviders;         ///< failed or crashed: never tried again for this model
    std::optional<ExecutionProvider> testing;            ///< being measured or checked; still set after a crash
    bool complete = false; ///< true once a provider has been settled on (it ran and its output was sound)

    juce::var toVar() const;

    /** Reads what toVar() wrote; nullopt if `value` isn't one (or is another formatVersion). */
    static std::optional<ProviderDecision> fromVar(const juce::var& value);
};

/** Chooses where each model runs and remembers it.

    GPU first (what separation uses): getTryOrder() gives the providers to try, the GPU ones first
    (WebGPU, then Core ML) and the CPU last, leaving out any that failed or crashed for the model
    before. ai::ProviderFallbackSeparator goes down that list: it creates the session, checks the
    first real chunk's output, and on any failure moves to the next provider, recording each step
    here (recordTrying() before a GPU session is created, recordSuccess() once its first output
    passed the check, recordFailure() when it failed), so a provider that fails or crashes the app
    is never tried again for the model. Nothing is measured up front.

    The full benchmark (choose(), below) is no longer on the separation path; it stays for tools
    and tests. In AccelerationMode::automatic, on a computer where GPU acceleration is available, the first use
    of a model runs a benchmark: one chunk of noise through the model on the CPU (the reference, when
    there is memory for it) and on each GPU candidate in turn (WebGPU, then Core ML), with
    core::MemoryGuard::check() before each. A candidate is rejected if its session can't be created
    or falls back to the CPU, its run fails, the process footprint grows past the budget, its output
    differs from the CPU's by more than the tolerance, or it isn't faster than the CPU. The fastest
    candidate left wins, otherwise the CPU. The decision is written to an io::AccelerationCache entry
    keyed by the model's SHA-256 together with ONNX Runtime's version (a new version decides again).

    Before each GPU candidate is measured the entry records it as being tested, so if the app crashes
    or is killed during the measurement that provider is marked bad for the model and never tried
    again; a candidate whose run fails is marked bad too. A benchmark cut short (low memory,
    cancelled) isn't remembered as a decision, so it runs again next time.

    In AccelerationMode::cpuOnly, or where GPU acceleration isn't available, the CPU is chosen at
    once: nothing is measured or read.

    Measuring is a function (Measure), so the logic is tested with made-up results; SeparatorBenchmark
    measures real models. Static only. Worker thread (it runs models), except the small helpers marked
    otherwise. */
class ProviderSelector
{
public:
    /** Measures the benchmark chunk on `provider`. */
    using Measure = std::function<BenchmarkMeasurement(ExecutionProvider provider)>;

    /** The proportion of the benchmark done, 0..1. Called with 0 when a benchmark starts, so the
        caller can say it is optimising; never called when no benchmark runs. */
    using Progress = std::function<void(double)>;

    /** What the selector needs from the computer; tests make their own. */
    struct Environment
    {
        bool gpuAvailable = false;                    ///< isGpuAccelerationAvailable()
        std::vector<ExecutionProvider> gpuCandidates; ///< getGpuCandidates()
        juce::String runtimeVersion;                  ///< Runtime::getVersion()

        /** Run before each measurement; a failure stops the benchmark (core::MemoryGuard::check).
            Empty: always ok. */
        std::function<juce::Result()> memoryCheck;

        /** False when memory is too low for the CPU reference run, which is then skipped (the GPU
            candidates are judged on memory only). Empty: always true. */
        std::function<bool()> canRunCpuReference;

        /** This computer, for a model of `modelBytes`: the CPU reference runs when the memory
            available would still be above core::MemoryGuard's threshold after loading the model
            twice over (an unknown amount allows it). Any thread except the audio thread. */
        static Environment forThisComputer(std::int64_t modelBytes);
    };

    /** The provider chosen for a model and how. */
    struct Choice
    {
        ExecutionProvider provider = ExecutionProvider::cpu;
        bool benchmarked = false; ///< a benchmark ran now
        bool fromCache = false;   ///< a stored decision was used
    };

    /** Chooses the provider for the model whose cache key is `key` (getCacheKey()): see the class
        notes. Returns ok with the choice (the CPU when anything is unclear),
        core::Job::cancelledResult() if `cancel` became true during a benchmark, or a failure only if
        the decision couldn't be written. Worker thread. */
    static juce::Result choose(const juce::String& key, AccelerationMode mode, const Environment& environment,
                               const io::AccelerationCache& cache, const Measure& measure,
                               const BenchmarkLimits& limits, const std::atomic<bool>* cancel, const Progress& progress,
                               Choice& choice);

    /** Judges `candidate` against the CPU's run `cpu` (null, or failed: no comparison, and the
        candidate is judged on its own run and memory only). A CPU measurement is accepted if it ran.
        Any thread. */
    static CandidateResult judge(const BenchmarkMeasurement& candidate, const BenchmarkMeasurement* cpu,
                                 const BenchmarkLimits& limits);

    /** The fastest accepted candidate's provider, or the CPU if none was accepted. Any thread. */
    static ExecutionProvider pick(const std::vector<CandidateResult>& candidates);

    /** RMS(candidate - reference) / RMS(reference) (the reference's RMS floored at 1e-9); infinity if
        the sizes differ, either is empty or the candidate has a value that isn't finite. Any thread. */
    static double getRelativeError(const std::vector<float>& candidate, const std::vector<float>& reference);

    /** The finished decision stored for `key` under ONNX Runtime `runtimeVersion`, or nullopt. Any
        thread except the audio thread. */
    static std::optional<ProviderDecision>
    getStoredDecision(const juce::String& key, const juce::String& runtimeVersion, const io::AccelerationCache& cache);

    /** The cache key for `model`: its SHA-256, or "model-<id>" (letters, digits, '-' and '_' only)
        when the catalogue has no hash for it. Any thread. */
    static juce::String getCacheKey(const ModelInfo& model);

    /** Forgets the decision for `model` and its Core ML cache ("Re-test"), so the next use tries the
        GPU again from the start. Any thread except the audio thread. */
    static juce::Result forget(const ModelInfo& model, const io::AccelerationCache& cache);

    // --- GPU first ------------------------------------------------------------------------------

    /** The providers to try for a model, in order: in cpuOnly mode, or where GPU acceleration isn't
        available, just the CPU. Otherwise environment.gpuCandidates (WebGPU, then Core ML) less the
        providers `stored` marks bad (or was testing when the app stopped: it crashed), the provider
        `stored` settled on (if any, and still a candidate) moved to the front, and the CPU last.
        `stored` from another ONNX Runtime version should be passed as nullopt. Any thread. */
    static std::vector<ExecutionProvider> getTryOrder(AccelerationMode mode, const Environment& environment,
                                                      const std::optional<ProviderDecision>& stored);

    /** getTryOrder() with the decision stored for `key` (if it is for environment.runtimeVersion).
        Any thread except the audio thread. */
    static std::vector<ExecutionProvider> getTryOrder(const juce::String& key, AccelerationMode mode,
                                                      const Environment& environment,
                                                      const io::AccelerationCache& cache);

    /** Notes in `key`'s decision that `provider` is about to be tried (its session created and first
        chunk checked), so a crash meanwhile marks it bad. A write that fails only loses that
        protection, so it is ignored. Any thread except the audio thread. */
    static void recordTrying(const juce::String& key, ExecutionProvider provider, const juce::String& runtimeVersion,
                             const io::AccelerationCache& cache);

    /** Undoes recordTrying() when the attempt ended with no verdict (cancelled, low on memory), so
        the provider isn't taken for one that crashed. Any thread except the audio thread. */
    static void recordAbandoned(const juce::String& key, const juce::String& runtimeVersion,
                                const io::AccelerationCache& cache);

    /** Notes that `provider` ran the model and its output passed the check: the decision becomes
        complete with `provider`. Any thread except the audio thread. */
    static juce::Result recordSuccess(const juce::String& key, ExecutionProvider provider,
                                      const juce::String& runtimeVersion, const io::AccelerationCache& cache);

    /** Notes that `provider` failed for the model (`reason` kept for the record): it is marked bad,
        and if it was the settled provider the decision is no longer complete. Any thread except the
        audio thread. */
    static juce::Result recordFailure(const juce::String& key, ExecutionProvider provider, const juce::String& reason,
                                      const juce::String& runtimeVersion, const io::AccelerationCache& cache);

private:
    ProviderSelector() = delete;
};

} // namespace gedit::ai
