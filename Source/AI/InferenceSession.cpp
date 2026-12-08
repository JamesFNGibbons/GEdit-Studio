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

#include "AI/InferenceSession.h"

#include "AI/Runtime.h"
#include "Core/Jobs/Job.h"

#include <onnxruntime_cxx_api.h>
#include <onnxruntime_session_options_config_keys.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#if JUCE_MAC
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

namespace gedit::ai
{

namespace
{

/** The number of values a tensor of `shape` holds, or nullopt if a dimension is negative (dynamic). */
std::optional<size_t> elementCount(const std::vector<std::int64_t>& shape)
{
    size_t count = 1;
    for (auto dim : shape)
    {
        if (dim < 0)
            return std::nullopt;
        count *= static_cast<size_t>(dim);
    }
    return count;
}

/** The shape `typeInfo` declares, with dynamic dimensions as -1; empty if it isn't a tensor. */
InferenceSession::Shape getDeclaredShape(const Ort::TypeInfo& typeInfo)
{
    if (typeInfo.GetONNXType() != ONNX_TYPE_TENSOR)
        return {};
    auto shape = typeInfo.GetTensorTypeAndShapeInfo().GetShape();
    for (auto& dim : shape)
        dim = std::max<std::int64_t>(dim, -1);
    return shape;
}

juce::String describeShape(const std::vector<std::int64_t>& shape)
{
    juce::StringArray dims;
    for (auto dim : shape)
        dims.add(juce::String(dim));
    return "[" + dims.joinIntoString(", ") + "]";
}

#if JUCE_MAC
/** The integer sysctl `name`, or nullopt if there is none. */
std::optional<int> readSysctlInt(const char* name)
{
    int value = 0;
    size_t size = sizeof(value);
    if (sysctlbyname(name, &value, &size, nullptr, 0) != 0 || size != sizeof(value))
        return std::nullopt;
    return value;
}
#endif

/** Appends `provider` to `options` with its getExecutionProviderOptions(), through the C API's
    generic SessionOptionsAppendExecutionProvider. Throws Ort::Exception on failure (e.g. "WebGPU
    execution provider is not supported in this build"). */
void appendProvider(Ort::SessionOptions& options, ExecutionProvider provider, const InferenceOptions& settings)
{
    if (provider == ExecutionProvider::cpu)
        return;

    const auto list = getExecutionProviderOptions(provider, settings);
    std::vector<const char*> keys, values;
    keys.reserve(list.size());
    values.reserve(list.size());
    for (const auto& [key, value] : list)
    {
        keys.push_back(key.c_str());
        values.push_back(value.c_str());
    }
    Ort::ThrowOnError(Ort::GetApi().SessionOptionsAppendExecutionProvider(options, getExecutionProviderName(provider),
                                                                          keys.data(), values.data(), keys.size()));
}

/** Creates an ONNX Runtime session for `model` on `provider`, with `settings`' threads and memory
    options. With `strict`, creation fails unless the provider takes every operator. Throws
    Ort::Exception on failure. */
Ort::Session makeSession(std::span<const std::byte> model, ExecutionProvider provider, bool strict,
                         const InferenceOptions& settings)
{
    Ort::SessionOptions options;
    options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    if (settings.cpuThreads > 0)
        options.SetIntraOpNumThreads(settings.cpuThreads);
    if (settings.interOpThreads > 0)
        options.SetInterOpNumThreads(settings.interOpThreads);
    if (!settings.useCpuMemoryArena)
        options.DisableCpuMemArena();
    if (settings.useDeviceAllocatorForInitializers)
        options.AddConfigEntry(kOrtSessionOptionsUseDeviceAllocatorForInitializers, "1");
    if (!settings.enableMemoryPattern)
        options.DisableMemPattern();
    if (settings.disablePrepacking)
        options.AddConfigEntry(kOrtSessionOptionsConfigDisablePrepacking, "1");

    if (provider != ExecutionProvider::cpu)
    {
        appendProvider(options, provider, settings);
        if (strict)
            options.AddConfigEntry(kOrtSessionOptionsDisableCPUEPFallback, "1");
    }

    return Ort::Session(*Runtime::getEnv(), model.data(), model.size(), options);
}

/** "Core ML" or "WebGPU", for messages. */
juce::String getDisplayName(ExecutionProvider provider)
{
    switch (provider)
    {
        case ExecutionProvider::coreml: return "Core ML";
        case ExecutionProvider::webGpu: return "WebGPU";
        case ExecutionProvider::cpu: break;
    }
    return "The CPU";
}

/** True if the loaded ONNX Runtime has `provider`. */
bool isProviderAvailable(ExecutionProvider provider)
{
    switch (provider)
    {
        case ExecutionProvider::coreml: return Runtime::isCoreMLAvailable();
        case ExecutionProvider::webGpu: return Runtime::isWebGpuAvailable();
        case ExecutionProvider::cpu: break;
    }
    return true;
}

/** Watches a cancel flag while a run is in progress and tells ONNX Runtime to stop when it is set.
    ONNX Runtime checks its terminate flag between operators. */
class CancelWatcher
{
public:
    CancelWatcher(const std::atomic<bool>* cancelFlag, Ort::RunOptions& runOptions)
    {
        if (cancelFlag == nullptr)
            return;

        if (cancelFlag->load())
        {
            runOptions.SetTerminate();
            return;
        }

        thread = std::thread(
            [this, cancelFlag, &runOptions]
            {
                std::unique_lock lock(mutex);
                while (!finished)
                {
                    if (cancelFlag->load())
                    {
                        runOptions.SetTerminate();
                        return;
                    }
                    wake.wait_for(lock, std::chrono::milliseconds(5));
                }
            });
    }

    ~CancelWatcher()
    {
        {
            const std::lock_guard lock(mutex);
            finished = true;
        }
        wake.notify_all();
        if (thread.joinable())
            thread.join();
    }

private:
    std::mutex mutex;
    std::condition_variable wake;
    bool finished = false;
    std::thread thread;

    JUCE_DECLARE_NON_COPYABLE(CancelWatcher)
};

} // namespace

const char* getExecutionProviderName(ExecutionProvider provider) noexcept
{
    // The short names SessionOptionsAppendExecutionProvider accepts (onnxruntime_c_api.h:
    // "CoreMLExecutionProvider (or CoreML)", "WebGpuExecutionProvider (or WebGPU)").
    switch (provider)
    {
        case ExecutionProvider::coreml: return "CoreML";
        case ExecutionProvider::webGpu: return "WebGPU";
        case ExecutionProvider::cpu: break;
    }
    return "CPU";
}

const char* getExecutionProviderRegisteredName(ExecutionProvider provider) noexcept
{
    switch (provider)
    {
        case ExecutionProvider::coreml: return "CoreMLExecutionProvider";
        case ExecutionProvider::webGpu: return "WebGpuExecutionProvider";
        case ExecutionProvider::cpu: break;
    }
    return "CPUExecutionProvider";
}

ProviderOptionList getExecutionProviderOptions(ExecutionProvider provider, const InferenceOptions& options)
{
    ProviderOptionList list;
    switch (provider)
    {
        case ExecutionProvider::coreml:
        {
            // Keys and values from coreml_provider_factory.h (kCoremlProviderOption_*).
            const char* units = "ALL";
            if (options.coreMLComputeUnits == CoreMLComputeUnits::cpuAndGpu)
                units = "CPUAndGPU";
            else if (options.coreMLComputeUnits == CoreMLComputeUnits::cpuAndNeuralEngine)
                units = "CPUAndNeuralEngine";
            list.emplace_back("MLComputeUnits", units);
            list.emplace_back("ModelFormat", options.coreMLUseMLProgram ? "MLProgram" : "NeuralNetwork");
            if (options.coreMLModelCacheDirectory != juce::File())
                list.emplace_back("ModelCacheDirectory",
                                  options.coreMLModelCacheDirectory.getFullPathName().toStdString());
            break;
        }
        case ExecutionProvider::webGpu:
            // Keys and values from onnxruntime/core/providers/webgpu/webgpu_provider_options.h. ONNX
            // Runtime stores them as session config entries "ep.webgpuexecutionprovider.<key>".
            list.emplace_back("preferredLayout", options.webGpuPreferredLayout == WebGpuLayout::nhwc ? "NHWC" : "NCHW");
            list.emplace_back("enableGraphCapture", options.webGpuGraphCapture ? "1" : "0");
            break;
        case ExecutionProvider::cpu: break;
    }
    return list;
}

int getRecommendedCpuThreads()
{
    int cores = 0;
#if JUCE_MAC
    if (const auto performance = readSysctlInt("hw.perflevel0.physicalcpu"); performance.has_value())
        cores = *performance;
    else if (const auto physical = readSysctlInt("hw.physicalcpu"); physical.has_value())
        cores = *physical;
#endif
    if (cores <= 0)
        cores = juce::SystemStats::getNumPhysicalCpus();
    return juce::jlimit(1, 6, cores - 1);
}

InferenceOptions InferenceOptions::forLargeCpuModel()
{
    InferenceOptions options;
    options.preferredProvider = ExecutionProvider::cpu;
    options.allowPartialOffload = false;
    options.cpuThreads = getRecommendedCpuThreads();
    options.interOpThreads = 1;
    options.useCpuMemoryArena = false;
    options.useDeviceAllocatorForInitializers = true;
    return options;
}

InferenceOptions InferenceOptions::forLargeGpuModel(ExecutionProvider provider, const juce::File& coreMLCacheDirectory)
{
    auto options = forLargeCpuModel();
    if (provider == ExecutionProvider::cpu)
        return options;

    options.preferredProvider = provider;
    options.allowPartialOffload = true;
    options.tryWholeModelFirst = false;
    options.coreMLComputeUnits = CoreMLComputeUnits::cpuAndGpu;
    options.coreMLUseMLProgram = true;
    options.coreMLModelCacheDirectory = coreMLCacheDirectory;
    options.webGpuPreferredLayout = WebGpuLayout::nchw;
    options.webGpuGraphCapture = false;
    // Memory (see the header): forLargeCpuModel() already sends the weights to the device allocator
    // and turns the CPU arena off; on the GPU the memory pattern planner only duplicates the
    // provider's buffers, and on WebGPU the CPU's pre-packed weight copies are never used.
    options.enableMemoryPattern = false;
    options.disablePrepacking = provider == ExecutionProvider::webGpu;
    return options;
}

struct InferenceSession::Impl
{
    Ort::Session session{nullptr};
    Ort::MemoryInfo cpuMemory{nullptr};
    ExecutionProvider provider = ExecutionProvider::cpu;
    bool partlyOnCpu = false;
    juce::String fallbackReason;
    std::vector<std::string> inputNames, outputNames;
    std::vector<Shape> inputShapes, outputShapes;
    Metadata metadata;
};

InferenceSession::InferenceSession(std::unique_ptr<Impl> i) : impl(std::move(i)) {}

InferenceSession::~InferenceSession() = default;

juce::Result InferenceSession::create(const juce::MemoryBlock& model, const InferenceOptions& options,
                                      std::unique_ptr<InferenceSession>& session)
{
    return create(std::span(static_cast<const std::byte*>(model.getData()), model.getSize()), options, session);
}

juce::Result InferenceSession::create(std::span<const std::byte> model, const InferenceOptions& options,
                                      std::unique_ptr<InferenceSession>& session)
{
    session.reset();

    if (auto loaded = Runtime::load(); loaded.failed())
        return loaded;

    if (model.empty())
        return juce::Result::fail("The model file is empty.");

    auto impl = std::make_unique<Impl>();

    try
    {
        // Try the preferred provider on the whole model, then (if allowed) on the parts it supports,
        // and finally the CPU alone.
        const auto preferred = options.preferredProvider;
        if (preferred != ExecutionProvider::cpu)
        {
            const auto name = getDisplayName(preferred);
            if (!isProviderAvailable(preferred))
            {
                impl->fallbackReason = name + " isn't available on this computer.";
            }
            else
            {
                const auto wholeModelFirst = options.tryWholeModelFirst || !options.allowPartialOffload;
                if (wholeModelFirst)
                {
                    try
                    {
                        impl->session = makeSession(model, preferred, true, options);
                        impl->provider = preferred;
                    }
                    catch (const std::exception& e)
                    {
                        impl->fallbackReason = name + " can't run the whole model: " + juce::String(e.what());
                    }
                }

                if (!impl->session && options.allowPartialOffload)
                {
                    try
                    {
                        impl->session = makeSession(model, preferred, false, options);
                        impl->provider = preferred;
                        // Only known when the whole-model attempt failed first.
                        impl->partlyOnCpu = wholeModelFirst;
                    }
                    catch (const std::exception& e)
                    {
                        impl->fallbackReason = name + " failed: " + juce::String(e.what());
                    }
                }
            }
        }

        if (!impl->session)
        {
            try
            {
                impl->session = makeSession(model, ExecutionProvider::cpu, false, options);
                impl->provider = ExecutionProvider::cpu;
            }
            catch (const std::exception& e)
            {
                return juce::Result::fail("The model couldn't be loaded: " + juce::String(e.what()));
            }
        }

        impl->cpuMemory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

        Ort::AllocatorWithDefaultOptions allocator;
        for (size_t i = 0; i < impl->session.GetInputCount(); ++i)
            impl->inputNames.emplace_back(impl->session.GetInputNameAllocated(i, allocator).get());
        for (size_t i = 0; i < impl->session.GetOutputCount(); ++i)
            impl->outputNames.emplace_back(impl->session.GetOutputNameAllocated(i, allocator).get());

        for (size_t i = 0; i < impl->session.GetInputCount(); ++i)
            impl->inputShapes.push_back(getDeclaredShape(impl->session.GetInputTypeInfo(i)));
        for (size_t i = 0; i < impl->session.GetOutputCount(); ++i)
            impl->outputShapes.push_back(getDeclaredShape(impl->session.GetOutputTypeInfo(i)));

        const auto modelMetadata = impl->session.GetModelMetadata();
        for (const auto& key : modelMetadata.GetCustomMetadataMapKeysAllocated(allocator))
        {
            if (key == nullptr)
                continue;
            const auto value = modelMetadata.LookupCustomMetadataMapAllocated(key.get(), allocator);
            impl->metadata[key.get()] = value != nullptr ? std::string(value.get()) : std::string();
        }
    }
    catch (const std::exception& e)
    {
        return juce::Result::fail("The model couldn't be loaded: " + juce::String(e.what()));
    }

    session.reset(new InferenceSession(std::move(impl)));
    return juce::Result::ok();
}

ExecutionProvider InferenceSession::getProvider() const noexcept { return impl->provider; }

bool InferenceSession::isPartlyOnCpu() const noexcept { return impl->partlyOnCpu; }

juce::String InferenceSession::getProviderDescription() const
{
    if (impl->provider == ExecutionProvider::cpu)
        return "CPU";
    const juce::String name(getExecutionProviderName(impl->provider));
    return impl->partlyOnCpu ? name + " + CPU" : name;
}

juce::String InferenceSession::getFallbackReason() const { return impl->fallbackReason; }

const std::vector<std::string>& InferenceSession::getInputNames() const noexcept { return impl->inputNames; }

const std::vector<std::string>& InferenceSession::getOutputNames() const noexcept { return impl->outputNames; }

const std::vector<InferenceSession::Shape>& InferenceSession::getInputShapes() const noexcept
{
    return impl->inputShapes;
}

const std::vector<InferenceSession::Shape>& InferenceSession::getOutputShapes() const noexcept
{
    return impl->outputShapes;
}

const InferenceSession::Metadata& InferenceSession::getMetadata() const noexcept { return impl->metadata; }

juce::Result InferenceSession::run(const Inputs& inputs, Outputs& outputs, const std::atomic<bool>* cancelFlag)
{
    const auto isKnown = [](const std::vector<std::string>& names, const std::string& name)
    { return std::find(names.begin(), names.end(), name) != names.end(); };

    // Checked here rather than left to ONNX Runtime, which would also log an error for it.
    for (const auto& name : impl->inputNames)
        if (inputs.find(name) == inputs.end())
            return juce::Result::fail("The model needs an input called \"" + juce::String(name) + "\".");

    try
    {
        std::vector<const char*> inputNames;
        std::vector<Ort::Value> inputValues;
        inputNames.reserve(inputs.size());
        inputValues.reserve(inputs.size());

        for (const auto& [name, tensor] : inputs)
        {
            if (!isKnown(impl->inputNames, name))
                return juce::Result::fail("The model has no input called \"" + juce::String(name) + "\".");

            const auto count = elementCount(tensor.shape);
            if (!count || *count != tensor.data.size())
                return juce::Result::fail("Input \"" + juce::String(name) + "\" has " +
                                          juce::String(static_cast<juce::int64>(tensor.data.size())) +
                                          " values, which doesn't match its shape " + describeShape(tensor.shape) +
                                          ".");

            // ONNX Runtime never writes to inputs; the C API just isn't const-correct here.
            inputNames.push_back(name.c_str());
            inputValues.push_back(
                Ort::Value::CreateTensor<float>(impl->cpuMemory, const_cast<float*>(tensor.data.data()),
                                                tensor.data.size(), tensor.shape.data(), tensor.shape.size()));
        }

        if (outputs.empty())
            for (const auto& name : impl->outputNames)
                outputs[name];

        std::vector<const char*> outputNames;
        std::vector<Ort::Value> outputValues;
        std::vector<Tensor*> unboundOutputs; // filled from tensors ONNX Runtime allocates
        outputNames.reserve(outputs.size());
        outputValues.reserve(outputs.size());

        for (auto& [name, tensor] : outputs)
        {
            if (!isKnown(impl->outputNames, name))
                return juce::Result::fail("The model has no output called \"" + juce::String(name) + "\".");

            outputNames.push_back(name.c_str());

            const auto count = elementCount(tensor.shape);
            if (!tensor.shape.empty() && count && *count > 0 && *count == tensor.data.size())
            {
                // The caller gave a buffer of the right size: ONNX Runtime writes straight into it.
                outputValues.push_back(Ort::Value::CreateTensor<float>(
                    impl->cpuMemory, tensor.data.data(), tensor.data.size(), tensor.shape.data(), tensor.shape.size()));
                unboundOutputs.push_back(nullptr);
            }
            else
            {
                outputValues.emplace_back(nullptr);
                unboundOutputs.push_back(&tensor);
            }
        }

        Ort::RunOptions runOptions;
        try
        {
            const CancelWatcher watcher(cancelFlag, runOptions);
            impl->session.Run(runOptions, inputNames.data(), inputValues.data(), inputValues.size(), outputNames.data(),
                              outputValues.data(), outputValues.size());
        }
        catch (const std::exception& e)
        {
            if (cancelFlag != nullptr && cancelFlag->load())
                return core::Job::cancelledResult();
            return juce::Result::fail("The model failed to run: " + juce::String(e.what()));
        }

        for (size_t i = 0; i < outputValues.size(); ++i)
        {
            auto* tensor = unboundOutputs[i];
            if (tensor == nullptr)
                continue;

            const auto info = outputValues[i].GetTensorTypeAndShapeInfo();
            if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
                return juce::Result::fail("Output \"" + juce::String(outputNames[i]) + "\" isn't float32.");

            tensor->shape = info.GetShape();
            const auto* data = outputValues[i].GetTensorData<float>();
            tensor->data.assign(data, data + info.GetElementCount());
        }
    }
    catch (const std::exception& e)
    {
        return juce::Result::fail("The model failed to run: " + juce::String(e.what()));
    }

    return juce::Result::ok();
}

} // namespace gedit::ai
