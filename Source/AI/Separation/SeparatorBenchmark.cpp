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

#include "AI/Separation/SeparatorBenchmark.h"

#include "AI/ChunkedRunner.h"
#include "AI/Separation/ModelCatalogue.h"
#include "AI/Separation/Separator.h"
#include "Core/Jobs/Job.h"
#include "Core/MemoryGuard.h"
#include "IO/AccelerationCache.h"
#include "IO/ModelStore.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace gedit::ai
{

namespace
{
/** Samples the process footprint every 10 ms on its own thread, from construction to stop(), and
    keeps the peak. */
class FootprintSampler
{
public:
    FootprintSampler() : start(core::MemoryGuard::queryProcessFootprintBytes())
    {
        if (!start.has_value())
            return;
        peak.store(*start);
        thread = std::thread(
            [this]
            {
                while (!stopping.load())
                {
                    sample();
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            });
    }

    ~FootprintSampler() { stop(); }

    /** The peak growth so far over the footprint at construction (0 where it is unknown). */
    std::int64_t getGrowth()
    {
        if (!start.has_value())
            return 0;
        sample();
        return std::max<std::int64_t>(0, peak.load() - *start);
    }

    /** Stops sampling and returns getGrowth(). */
    std::int64_t stop()
    {
        stopping.store(true);
        if (thread.joinable())
            thread.join();
        return getGrowth();
    }

private:
    void sample()
    {
        if (const auto now = core::MemoryGuard::queryProcessFootprintBytes(); now.has_value())
        {
            auto previous = peak.load();
            while (*now > previous && !peak.compare_exchange_weak(previous, *now))
            {
            }
        }
    }

    const std::optional<std::int64_t> start;
    std::atomic<std::int64_t> peak{0};
    std::atomic<bool> stopping{false};
    std::thread thread;

    JUCE_DECLARE_NON_COPYABLE(FootprintSampler)
};

/** Two channels of `length` samples of quiet, deterministic noise: the same on every provider. */
juce::AudioBuffer<float> makeNoise(int length)
{
    juce::AudioBuffer<float> mix(2, length);
    juce::Random random(0x6ed17);
    for (int channel = 0; channel < mix.getNumChannels(); ++channel)
    {
        auto* samples = mix.getWritePointer(channel);
        for (int i = 0; i < length; ++i)
            samples[i] = (random.nextFloat() * 2.0f - 1.0f) * 0.25f;
    }
    return mix;
}

/** Runs the benchmark chunk on `provider`. */
BenchmarkMeasurement measureOnce(const ModelInfo& model, const juce::MemoryBlock& bytes, ExecutionProvider provider,
                                 const io::AccelerationCache& cache, const BenchmarkLimits& limits,
                                 const std::atomic<bool>* cancel)
{
    BenchmarkMeasurement measured;
    measured.provider = provider;

    const auto key = ProviderSelector::getCacheKey(model);
    if (provider == ExecutionProvider::coreml)
    {
        if (const auto created = cache.createCoreMLCacheFolder(key); created.failed())
        {
            measured.result = created;
            return measured;
        }
    }
    const auto options = ModelCatalogue::getInferenceOptions(model.id, provider, cache.getCoreMLCacheFolder(key));

    FootprintSampler footprint;
    auto error = juce::Result::ok();
    auto separator = ModelCatalogue::createSeparator(model, bytes, options, &error);
    if (separator == nullptr)
    {
        measured.footprintGrowthBytes = footprint.stop();
        measured.result = error.failed() ? error : juce::Result::fail("The model couldn't be loaded.");
        return measured;
    }

    if (provider != ExecutionProvider::cpu && separator->getProviderDescription() == "CPU")
    {
        measured.footprintGrowthBytes = footprint.stop();
        measured.result = juce::Result::fail(getEngineName(provider) + " couldn't run this model.");
        return measured;
    }

    if (const auto growth = footprint.getGrowth(); growth > limits.footprintBudgetBytes)
    {
        separator.reset();
        measured.footprintGrowthBytes = footprint.stop();
        measured.result = juce::Result::ok(); // judged on its memory, not a failure
        return measured;
    }

    const auto mix = makeNoise(SeparatorBenchmark::getBenchmarkLength(model.id));
    std::vector<juce::AudioBuffer<float>> stems;
    const auto warmUps = provider == ExecutionProvider::cpu ? 0 : std::max(0, limits.warmUpRuns);
    for (int i = 0; i < warmUps; ++i)
    {
        if (const auto ran = separator->separate(mix, stems, cancel, {}); ran.failed())
        {
            separator.reset();
            measured.footprintGrowthBytes = footprint.stop();
            measured.result = ran;
            return measured;
        }
    }

    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto ran = separator->separate(mix, stems, cancel, {});
    measured.seconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
    separator.reset();
    measured.footprintGrowthBytes = footprint.stop();
    if (ran.failed())
    {
        measured.result = ran;
        return measured;
    }

    size_t total = 0;
    for (const auto& stem : stems)
        total += static_cast<size_t>(stem.getNumChannels()) * static_cast<size_t>(stem.getNumSamples());
    measured.output.reserve(total);
    for (const auto& stem : stems)
        for (int channel = 0; channel < stem.getNumChannels(); ++channel)
        {
            const auto* samples = stem.getReadPointer(channel);
            measured.output.insert(measured.output.end(), samples, samples + stem.getNumSamples());
        }
    return measured;
}
} // namespace

int SeparatorBenchmark::getBenchmarkLength(const juce::String& modelId)
{
    if (const auto roformer = ModelCatalogue::getRoFormerParameters(modelId))
    {
        ChunkSettings settings;
        settings.chunkLength = roformer->segmentSamples;
        settings.numOverlap = std::max(1, roformer->numOverlap);
        settings.numStems = std::max(1, roformer->numStems);
        const ChunkedRunner runner(settings);
        auto length = std::max(1, roformer->segmentSamples);
        while (length > 1 && runner.getNumChunks(length) > 1)
            length /= 2;
        return length;
    }

    if (const auto spectrogram = ModelCatalogue::getSpectrogramParameters(modelId))
    {
        // Short enough for a single model call, like the RoFormers.
        ChunkSettings settings;
        settings.chunkLength = spectrogram->segmentSamples;
        settings.numOverlap = 1;
        settings.stepLength = spectrogram->getStep();
        settings.numStems = std::max(1, spectrogram->numStems);
        const ChunkedRunner runner(settings);
        auto length = std::max(1, spectrogram->segmentSamples);
        while (length > 1 && runner.getNumChunks(length) > 1)
            length /= 2;
        return length;
    }

    if (const auto mdx = ModelCatalogue::getMdxParameters(modelId))
        return std::max(1, mdx->hopSize * (mdx->dimT - 1) / 2);

    return 4 * 44100;
}

ProviderSelector::Measure SeparatorBenchmark::makeMeasure(const ModelInfo& model,
                                                          std::function<juce::Result(juce::MemoryBlock&)> readModel,
                                                          const io::AccelerationCache& cache,
                                                          const BenchmarkLimits& limits,
                                                          const std::atomic<bool>* cancel)
{
    auto bytes = std::make_shared<juce::MemoryBlock>();
    auto readResult = std::make_shared<std::optional<juce::Result>>();
    return [model, read = std::move(readModel), bytes, readResult, &cache, limits,
            cancel](ExecutionProvider provider) -> BenchmarkMeasurement
    {
        if (!readResult->has_value())
            *readResult = read ? read(*bytes) : juce::Result::fail("The model can't be read.");

        if (readResult->value().failed())
        {
            BenchmarkMeasurement failed;
            failed.provider = provider;
            failed.result = readResult->value();
            return failed;
        }
        return measureOnce(model, *bytes, provider, cache, limits, cancel);
    };
}

juce::Result SeparatorBenchmark::chooseOptions(const ModelInfo& model, const io::ModelStore& store,
                                               AccelerationMode mode, const io::AccelerationCache& cache,
                                               const std::atomic<bool>* cancel,
                                               const ProviderSelector::Progress& progress, InferenceOptions& options,
                                               ProviderSelector::Choice& choice)
{
    choice = {};
    options = ModelCatalogue::getInferenceOptions(model.id);
    if (!ModelCatalogue::canUseGpu(model.id))
        return juce::Result::ok(); // the CPU, without benchmarking a GPU it would not use

    const auto limits = BenchmarkLimits::forThisComputer();
    const auto fileName = model.fileName;
    const auto measure = makeMeasure(
        model, [&store, fileName](juce::MemoryBlock& bytes) { return store.read(fileName, bytes); }, cache, limits,
        cancel);

    const auto key = ProviderSelector::getCacheKey(model);
    const auto chosen =
        ProviderSelector::choose(key, mode, ProviderSelector::Environment::forThisComputer(model.sizeBytes), cache,
                                 measure, limits, cancel, progress, choice);
    if (core::Job::isCancelledResult(chosen))
        return chosen;

    // The benchmark made the Core ML cache; it may have been deleted since. Without it, Core ML
    // compiles into a temporary folder instead.
    auto coreMLCache = cache.getCoreMLCacheFolder(key);
    if (choice.provider == ExecutionProvider::coreml && cache.createCoreMLCacheFolder(key).failed())
        coreMLCache = juce::File();
    options = ModelCatalogue::getInferenceOptions(model.id, choice.provider, coreMLCache);
    return chosen;
}

} // namespace gedit::ai
