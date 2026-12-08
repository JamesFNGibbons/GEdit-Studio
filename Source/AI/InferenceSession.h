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

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace gedit::ai
{

/** Where a model's operators run. */
enum class ExecutionProvider
{
    cpu,   ///< ONNX Runtime's own CPU kernels: available everywhere, the reference results
    coreml ///< Apple's Core ML: the GPU and Neural Engine on Apple Silicon (macOS only)
};

/** The best provider for this platform: CoreML on macOS, otherwise the CPU. */
inline constexpr ExecutionProvider defaultExecutionProvider =
#if JUCE_MAC
    ExecutionProvider::coreml;
#else
    ExecutionProvider::cpu;
#endif

/** How to create an InferenceSession. */
struct InferenceOptions
{
    /** The provider to try first. If it can't run the model (or isn't available), the session falls
        back to the CPU and says why in InferenceSession::getFallbackReason(). */
    ExecutionProvider preferredProvider = defaultExecutionProvider;

    /** If the preferred provider supports only part of the model, run that part on it and the rest on
        the CPU (true), or run the whole model on the CPU (false). */
    bool allowPartialOffload = true;

    /** Threads for the CPU parts of the model (intra-op); 0 lets ONNX Runtime choose (one per core). */
    int cpuThreads = 0;

    /** Threads for running independent operators side by side (inter-op); 0 lets ONNX Runtime
        choose. */
    int interOpThreads = 0;

    /** Use ONNX Runtime's CPU memory arena (true, the default: fast, but it grows to the largest
        working set and never gives memory back) or plain allocations (false: freed as soon as each
        operator is done with them). */
    bool useCpuMemoryArena = true;

    /** Allocate the model's weights (initializers) with the device allocator instead of the arena,
        so a large model's weights aren't rounded up into arena blocks
        ("session.use_device_allocator_for_initializers"). */
    bool useDeviceAllocatorForInitializers = false;

    /** For a large model (hundreds of MB, like the fp16 RoFormers): Core ML's compile of such a graph
        can take minutes and gigabytes, so it runs on the CPU, with getRecommendedCpuThreads()
        intra-op threads, one inter-op thread, no CPU memory arena, the device allocator for its
        weights and every graph optimisation. */
    static InferenceOptions forLargeCpuModel();
};

/** Intra-op threads for heavy CPU inference: the performance cores less one (left for the UI and
    audio), clamped to 1..6. On macOS the performance cores are sysctl hw.perflevel0.physicalcpu
    (falling back to hw.physicalcpu); elsewhere the physical core count. Any thread. */
int getRecommendedCpuThreads();

/** A float32 input tensor that the caller owns; it is passed to the model without being copied and
    must stay valid until InferenceSession::run() returns. `data.size()` must equal the product of
    `shape`. */
struct TensorView
{
    std::vector<std::int64_t> shape;
    std::span<const float> data;
};

/** A float32 output tensor, owned. */
struct Tensor
{
    std::vector<std::int64_t> shape;
    std::vector<float> data;
};

/** One loaded neural-network model, ready to run: a thin, exception-free wrapper over an ONNX Runtime
    session.

    Created from the model's bytes in memory (read them with io::ModelStore; the bytes may be freed
    once create() returns). Picks an execution provider when it is created, preferring the one in
    InferenceOptions (CoreML on macOS) and falling back to the CPU automatically if that provider is
    unavailable, fails, or doesn't support the model; getProvider() reports what is in use. Every
    failure comes back as a juce::Result; no exception ever leaves this class.

    Threads: inference is heavy and can take seconds. Create and run sessions only on worker
    threads (normally inside a core::Job), never on the message thread and NEVER on the audio
    thread. run() may be called from several threads at once. Owned by whoever created it; destroy
    it on any thread once no run() is in progress. */
class InferenceSession
{
public:
    /** Model inputs, by input name. */
    using Inputs = std::map<std::string, TensorView>;

    /** Model outputs, by output name. */
    using Outputs = std::map<std::string, Tensor>;

    /** The model's custom metadata (ONNX ModelProto.metadata_props), key to value. */
    using Metadata = std::map<std::string, std::string>;

    /** A tensor's shape as the model declares it; a dynamic (or symbolic) dimension is -1. */
    using Shape = std::vector<std::int64_t>;

    /** Loads `model` (the bytes of an .onnx file). On success sets `session` and returns ok; on
        failure leaves `session` empty and returns a message a user can understand. Worker thread. */
    static juce::Result create(std::span<const std::byte> model, const InferenceOptions& options,
                               std::unique_ptr<InferenceSession>& session);

    /** create() for a juce::MemoryBlock. Worker thread. */
    static juce::Result create(const juce::MemoryBlock& model, const InferenceOptions& options,
                               std::unique_ptr<InferenceSession>& session);

    /** Any thread, while no run() is in progress. */
    ~InferenceSession();

    /** The provider the model runs on. Any thread. */
    ExecutionProvider getProvider() const noexcept;

    /** True if getProvider() is not the CPU but some of the model's operators still run on the CPU
        (the provider didn't support them). Any thread. */
    bool isPartlyOnCpu() const noexcept;

    /** "CoreML", "CoreML + CPU" or "CPU", for logs and diagnostics. Any thread. */
    juce::String getProviderDescription() const;

    /** Why the preferred provider isn't running the whole model, or an empty string if it is. Any
        thread. */
    juce::String getFallbackReason() const;

    /** The model's input names, in the model's order. Any thread. */
    const std::vector<std::string>& getInputNames() const noexcept;

    /** The model's output names, in the model's order. Any thread. */
    const std::vector<std::string>& getOutputNames() const noexcept;

    /** The declared shape of each input, in getInputNames() order (empty for a non-tensor input).
        Any thread. */
    const std::vector<Shape>& getInputShapes() const noexcept;

    /** The declared shape of each output, in getOutputNames() order (empty for a non-tensor output).
        Any thread. */
    const std::vector<Shape>& getOutputShapes() const noexcept;

    /** The model's custom metadata (ONNX metadata_props), e.g. Unblend's "stft_n_fft" or "sources".
        Empty if the model has none. Any thread. */
    const Metadata& getMetadata() const noexcept;

    /** Runs the model on `inputs`, which must name every input the model needs.

        `outputs` says which outputs to compute: list their names as keys, or leave it empty for
        all of them. An entry whose shape is already set and whose data already has that many
        values is written in place (no copy); any other entry is resized and filled.

        If `cancelFlag` is given and becomes true (e.g. core::JobContext::getCancelFlag()), the run
        stops as soon as ONNX Runtime notices and returns core::Job::cancelledResult(); `outputs`
        is then undefined. Worker thread. */
    juce::Result run(const Inputs& inputs, Outputs& outputs, const std::atomic<bool>* cancelFlag = nullptr);

private:
    struct Impl;
    explicit InferenceSession(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InferenceSession)
};

} // namespace gedit::ai
