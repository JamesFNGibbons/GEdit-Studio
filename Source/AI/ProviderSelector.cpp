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

#include "AI/ProviderSelector.h"

#include "AI/Runtime.h"
#include "Core/Jobs/Job.h"
#include "Core/MemoryGuard.h"
#include "IO/AccelerationCache.h"
#include "IO/AppSettings.h"

#include <algorithm>
#include <cmath>
#include <limits>

#if JUCE_MAC
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

namespace gedit::ai
{

namespace
{
juce::String formatGigabytes(std::int64_t bytes)
{
    return juce::String(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 1) + " GB";
}

bool contains(const std::vector<ExecutionProvider>& providers, ExecutionProvider provider)
{
    return std::find(providers.begin(), providers.end(), provider) != providers.end();
}

juce::var toVar(const CandidateResult& result)
{
    auto* object = new juce::DynamicObject();
    object->setProperty("provider", toString(result.provider));
    object->setProperty("accepted", result.accepted);
    object->setProperty("seconds", result.seconds);
    object->setProperty("footprintGrowthBytes", static_cast<juce::int64>(result.footprintGrowthBytes));
    object->setProperty("error", std::isfinite(result.error) ? result.error : 1.0e9);
    object->setProperty("reason", result.reason);
    return juce::var(object);
}

std::optional<CandidateResult> candidateFromVar(const juce::var& value)
{
    if (!value.isObject())
        return std::nullopt;
    const auto provider = executionProviderFromString(value.getProperty("provider", {}).toString());
    if (!provider.has_value())
        return std::nullopt;

    CandidateResult result;
    result.provider = *provider;
    result.accepted = static_cast<bool>(value.getProperty("accepted", false));
    result.seconds = static_cast<double>(value.getProperty("seconds", 0.0));
    result.footprintGrowthBytes = static_cast<juce::int64>(value.getProperty("footprintGrowthBytes", 0));
    result.error = static_cast<double>(value.getProperty("error", -1.0));
    result.reason = value.getProperty("reason", {}).toString();
    return result;
}

/** Writes `decision` for `key`, ignoring a failure when `mustSucceed` is false (an in-progress
    marker that can't be written only loses crash protection). */
juce::Result store(const io::AccelerationCache& cache, const juce::String& key, const ProviderDecision& decision,
                   bool mustSucceed)
{
    const auto written = cache.writeDecision(key, decision.toVar());
    return mustSucceed ? written : juce::Result::ok();
}
} // namespace

// --- settings and hardware ---------------------------------------------------------------------------
AccelerationMode AccelerationSettings::getDefault()
{
    return isGpuAccelerationAvailable() ? AccelerationMode::automatic : AccelerationMode::cpuOnly;
}

AccelerationMode AccelerationSettings::get(const io::AppSettings& settings)
{
    if (!isGpuAccelerationAvailable())
        return AccelerationMode::cpuOnly;
    return fromString(settings.getString(key)).value_or(AccelerationMode::automatic);
}

void AccelerationSettings::set(io::AppSettings& settings, AccelerationMode mode)
{
    settings.setString(key, toString(mode));
}

juce::String AccelerationSettings::toString(AccelerationMode mode)
{
    return mode == AccelerationMode::cpuOnly ? "cpuOnly" : "automatic";
}

std::optional<AccelerationMode> AccelerationSettings::fromString(const juce::String& text)
{
    if (text == "automatic")
        return AccelerationMode::automatic;
    if (text == "cpuOnly")
        return AccelerationMode::cpuOnly;
    return std::nullopt;
}


// --- memory budget ----------------------------------------------------------------------------------
std::int64_t FootprintBudget::compute(std::optional<std::int64_t> physicalBytes,
                                      std::optional<std::int64_t> footprintBytes)
{
    if (!physicalBytes.has_value() || *physicalBytes <= 0)
        return minimumBytes;
    const auto left = std::max<std::int64_t>(0, *physicalBytes - std::max<std::int64_t>(0, footprintBytes.value_or(0)));
    return std::min(maximumBytes, std::max(minimumBytes, left / 2));
}

std::int64_t FootprintBudget::forThisComputer()
{
    const auto megabytes = juce::SystemStats::getMemorySizeInMegabytes();
    const auto physical =
        megabytes > 0 ? std::optional<std::int64_t>(std::int64_t{megabytes} * 1024 * 1024) : std::nullopt;
    return compute(physical, core::MemoryGuard::queryProcessFootprintBytes());
}

BenchmarkLimits BenchmarkLimits::forThisComputer()
{
    BenchmarkLimits limits;
    limits.footprintBudgetBytes = FootprintBudget::forThisComputer();
    return limits;
}

bool isAppleSilicon()
{
#if JUCE_MAC
    int value = 0;
    size_t size = sizeof(value);
    return sysctlbyname("hw.optional.arm64", &value, &size, nullptr, 0) == 0 && size == sizeof(value) && value == 1;
#else
    return false;
#endif
}

bool isGpuAccelerationAvailable(bool appleSilicon, const juce::StringArray& availableProviders)
{
    return appleSilicon &&
           (availableProviders.contains(getExecutionProviderRegisteredName(ExecutionProvider::webGpu)) ||
            availableProviders.contains(getExecutionProviderRegisteredName(ExecutionProvider::coreml)));
}

bool isGpuAccelerationAvailable()
{
    const auto appleSilicon = isAppleSilicon();
    // Only ask ONNX Runtime (loading it) where the answer can be yes.
    return appleSilicon && isGpuAccelerationAvailable(appleSilicon, Runtime::getAvailableProviders());
}

std::vector<ExecutionProvider> getGpuCandidates()
{
    std::vector<ExecutionProvider> candidates;
    if (!isGpuAccelerationAvailable())
        return candidates;
    if (Runtime::isWebGpuAvailable())
        candidates.push_back(ExecutionProvider::webGpu);
    if (Runtime::isCoreMLAvailable())
        candidates.push_back(ExecutionProvider::coreml);
    return candidates;
}

juce::String getEngineName(ExecutionProvider provider)
{
    switch (provider)
    {
        case ExecutionProvider::webGpu: return "GPU (WebGPU)";
        case ExecutionProvider::coreml: return "GPU (Core ML)";
        case ExecutionProvider::cpu: break;
    }
    return "CPU";
}

juce::String toString(ExecutionProvider provider)
{
    switch (provider)
    {
        case ExecutionProvider::webGpu: return "webGpu";
        case ExecutionProvider::coreml: return "coreml";
        case ExecutionProvider::cpu: break;
    }
    return "cpu";
}

std::optional<ExecutionProvider> executionProviderFromString(const juce::String& text)
{
    for (const auto provider : {ExecutionProvider::cpu, ExecutionProvider::coreml, ExecutionProvider::webGpu})
        if (text == toString(provider))
            return provider;
    return std::nullopt;
}

// --- decision ---------------------------------------------------------------------------------------
juce::var ProviderDecision::toVar() const
{
    auto* object = new juce::DynamicObject();
    object->setProperty("format", formatVersion);
    object->setProperty("provider", ai::toString(provider));
    object->setProperty("runtimeVersion", runtimeVersion);
    object->setProperty("complete", complete);
    if (testing.has_value())
        object->setProperty("testing", ai::toString(*testing));

    juce::Array<juce::var> bad;
    for (const auto p : badProviders)
        bad.add(ai::toString(p));
    object->setProperty("badProviders", bad);

    juce::Array<juce::var> measured;
    for (const auto& candidate : candidates)
        measured.add(ai::toVar(candidate));
    object->setProperty("candidates", measured);
    return juce::var(object);
}

std::optional<ProviderDecision> ProviderDecision::fromVar(const juce::var& value)
{
    if (!value.isObject() || static_cast<int>(value.getProperty("format", 0)) != formatVersion)
        return std::nullopt;

    const auto provider = executionProviderFromString(value.getProperty("provider", {}).toString());
    if (!provider.has_value())
        return std::nullopt;

    ProviderDecision decision;
    decision.provider = *provider;
    decision.runtimeVersion = value.getProperty("runtimeVersion", {}).toString();
    decision.complete = static_cast<bool>(value.getProperty("complete", false));
    if (value.hasProperty("testing"))
        decision.testing = executionProviderFromString(value.getProperty("testing", {}).toString());

    const auto badList = value.getProperty("badProviders", {});
    if (const auto* bad = badList.getArray())
        for (const auto& entry : *bad)
            if (const auto p = executionProviderFromString(entry.toString()); p.has_value())
                decision.badProviders.push_back(*p);

    const auto candidateList = value.getProperty("candidates", {});
    if (const auto* measured = candidateList.getArray())
        for (const auto& entry : *measured)
            if (auto candidate = candidateFromVar(entry); candidate.has_value())
                decision.candidates.push_back(std::move(*candidate));
    return decision;
}

// --- selector ---------------------------------------------------------------------------------------
ProviderSelector::Environment ProviderSelector::Environment::forThisComputer(std::int64_t modelBytes)
{
    Environment environment;
    environment.gpuAvailable = isGpuAccelerationAvailable();
    environment.gpuCandidates = getGpuCandidates();
    environment.runtimeVersion = Runtime::getVersion();
    environment.memoryCheck = [] { return core::MemoryGuard::check(); };
    environment.canRunCpuReference = [modelBytes]
    {
        const auto available = core::MemoryGuard::getAvailableBytes();
        return !available.has_value() ||
               *available > core::MemoryGuard::defaultThresholdBytes + 2 * std::max<std::int64_t>(modelBytes, 0);
    };
    return environment;
}

double ProviderSelector::getRelativeError(const std::vector<float>& candidate, const std::vector<float>& reference)
{
    constexpr auto infinity = std::numeric_limits<double>::infinity();
    if (candidate.empty() || candidate.size() != reference.size())
        return infinity;

    double difference = 0.0, power = 0.0;
    for (size_t i = 0; i < candidate.size(); ++i)
    {
        const auto c = static_cast<double>(candidate[i]);
        const auto r = static_cast<double>(reference[i]);
        if (!std::isfinite(c))
            return infinity;
        difference += (c - r) * (c - r);
        power += r * r;
    }
    const auto count = static_cast<double>(candidate.size());
    return std::sqrt(difference / count) / std::max(std::sqrt(power / count), 1.0e-9);
}

CandidateResult ProviderSelector::judge(const BenchmarkMeasurement& candidate, const BenchmarkMeasurement* cpu,
                                        const BenchmarkLimits& limits)
{
    CandidateResult result;
    result.provider = candidate.provider;
    result.seconds = candidate.seconds;
    result.footprintGrowthBytes = candidate.footprintGrowthBytes;

    if (candidate.result.failed())
    {
        result.reason = candidate.result.getErrorMessage();
        return result;
    }

    if (candidate.provider == ExecutionProvider::cpu)
    {
        result.accepted = true;
        return result;
    }

    if (candidate.footprintGrowthBytes > limits.footprintBudgetBytes)
    {
        result.reason = "Used " + formatGigabytes(candidate.footprintGrowthBytes) + " more memory (the limit is " +
                        formatGigabytes(limits.footprintBudgetBytes) + ").";
        return result;
    }

    if (cpu != nullptr && cpu->result.wasOk())
    {
        result.error = getRelativeError(candidate.output, cpu->output);
        if (!(result.error <= limits.tolerance))
        {
            result.reason = "Its results didn't match the CPU's.";
            return result;
        }
        if (!(candidate.seconds < cpu->seconds))
        {
            result.reason = "It wasn't faster than the CPU.";
            return result;
        }
    }

    result.accepted = true;
    return result;
}

ExecutionProvider ProviderSelector::pick(const std::vector<CandidateResult>& candidates)
{
    const CandidateResult* best = nullptr;
    for (const auto& candidate : candidates)
        if (candidate.accepted && (best == nullptr || candidate.seconds < best->seconds))
            best = &candidate;
    return best != nullptr ? best->provider : ExecutionProvider::cpu;
}

std::optional<ProviderDecision> ProviderSelector::getStoredDecision(const juce::String& key,
                                                                    const juce::String& runtimeVersion,
                                                                    const io::AccelerationCache& cache)
{
    const auto stored = cache.readDecision(key);
    if (!stored.has_value())
        return std::nullopt;
    auto decision = ProviderDecision::fromVar(*stored);
    if (!decision.has_value() || !decision->complete || decision->runtimeVersion != runtimeVersion)
        return std::nullopt;
    return decision;
}

juce::String ProviderSelector::getCacheKey(const ModelInfo& model)
{
    if (io::AccelerationCache::isValidKey(model.sha256))
        return model.sha256.toLowerCase();

    juce::String id;
    for (const auto c : model.id)
        id << (juce::CharacterFunctions::isLetterOrDigit(c) || c == '-' || c == '_' ? juce::String::charToString(c)
                                                                                    : juce::String("_"));
    return "model-" + id.substring(0, 100);
}

juce::Result ProviderSelector::forget(const ModelInfo& model, const io::AccelerationCache& cache)
{
    return cache.clear(getCacheKey(model));
}

juce::Result ProviderSelector::choose(const juce::String& key, AccelerationMode mode, const Environment& environment,
                                      const io::AccelerationCache& cache, const Measure& measure,
                                      const BenchmarkLimits& limits, const std::atomic<bool>* cancel,
                                      const Progress& progress, Choice& choice)
{
    choice = {};

    // Nothing to choose: no benchmark, nothing read.
    if (mode == AccelerationMode::cpuOnly || !environment.gpuAvailable || environment.gpuCandidates.empty() ||
        !measure || !io::AccelerationCache::isValidKey(key))
        return juce::Result::ok();

    std::vector<ExecutionProvider> bad;
    if (const auto stored = cache.readDecision(key); stored.has_value())
    {
        if (const auto previous = ProviderDecision::fromVar(*stored);
            previous.has_value() && previous->runtimeVersion == environment.runtimeVersion)
        {
            if (previous->complete)
            {
                // A provider that has since gone (another ONNX Runtime build) falls back to the CPU.
                choice.fromCache = true;
                if (contains(environment.gpuCandidates, previous->provider))
                    choice.provider = previous->provider;
                return juce::Result::ok();
            }

            // An unfinished benchmark: what failed stays bad, and a provider still marked as being
            // tested crashed (or the app was killed) while it was measured.
            bad = previous->badProviders;
            if (previous->testing.has_value() && !contains(bad, *previous->testing))
                bad.push_back(*previous->testing);
        }
    }

    ProviderDecision decision;
    decision.runtimeVersion = environment.runtimeVersion;
    decision.badProviders = bad;

    std::vector<ExecutionProvider> candidates;
    for (const auto provider : environment.gpuCandidates)
        if (provider != ExecutionProvider::cpu && !contains(bad, provider))
            candidates.push_back(provider);

    if (candidates.empty())
    {
        decision.complete = true;
        return store(cache, key, decision, true);
    }

    choice.benchmarked = true;
    const auto steps = static_cast<double>(candidates.size() + 1);
    double done = 0.0;
    const auto report = [&progress, &done, steps]
    {
        if (progress)
            progress(juce::jlimit(0.0, 1.0, done / steps));
    };
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };
    const auto memoryOk = [&environment] { return !environment.memoryCheck || environment.memoryCheck().wasOk(); };
    report();

    // The CPU reference.
    std::optional<BenchmarkMeasurement> cpu;
    bool finished = true;
    if (!environment.canRunCpuReference || environment.canRunCpuReference())
    {
        if (!memoryOk())
            return juce::Result::ok(); // nothing measured: the CPU, decided another time
        cpu = measure(ExecutionProvider::cpu);
        cpu->provider = ExecutionProvider::cpu;
        if (isCancelled())
            return core::Job::cancelledResult();
        if (cpu->result.failed())
            return juce::Result::ok(); // the model doesn't run at all: the separation will say why
        decision.candidates.push_back(judge(*cpu, nullptr, limits));
    }
    done += 1.0;
    report();

    for (const auto provider : candidates)
    {
        if (isCancelled())
            return core::Job::cancelledResult();
        if (!memoryOk())
        {
            finished = false;
            break;
        }

        decision.testing = provider;
        store(cache, key, decision, false);

        auto measured = measure(provider);
        measured.provider = provider;
        if (isCancelled())
        {
            decision.testing.reset();
            store(cache, key, decision, false);
            return core::Job::cancelledResult();
        }

        decision.testing.reset();
        if (measured.result.failed())
            decision.badProviders.push_back(provider);
        decision.candidates.push_back(judge(measured, cpu.has_value() ? &*cpu : nullptr, limits));
        store(cache, key, decision, false);

        done += 1.0;
        report();
    }

    decision.provider = pick(decision.candidates);
    decision.complete = finished;
    choice.provider = decision.provider;
    return store(cache, key, decision, finished);
}


// --- GPU first --------------------------------------------------------------------------------------
namespace
{
/** The decision stored for `key` under `runtimeVersion` (finished or not), or a new one. */
ProviderDecision loadOrStart(const juce::String& key, const juce::String& runtimeVersion,
                             const io::AccelerationCache& cache)
{
    if (const auto stored = cache.readDecision(key); stored.has_value())
        if (auto decision = ProviderDecision::fromVar(*stored);
            decision.has_value() && decision->runtimeVersion == runtimeVersion)
            return std::move(*decision);

    ProviderDecision fresh;
    fresh.runtimeVersion = runtimeVersion;
    return fresh;
}
} // namespace

std::vector<ExecutionProvider> ProviderSelector::getTryOrder(AccelerationMode mode, const Environment& environment,
                                                             const std::optional<ProviderDecision>& stored)
{
    std::vector<ExecutionProvider> order;
    if (mode != AccelerationMode::cpuOnly && environment.gpuAvailable)
    {
        std::vector<ExecutionProvider> bad;
        if (stored.has_value())
        {
            bad = stored->badProviders;
            if (stored->testing.has_value())
                bad.push_back(*stored->testing); // it was being tried when the app stopped: it crashed
        }

        for (const auto provider : environment.gpuCandidates)
            if (provider != ExecutionProvider::cpu && !contains(bad, provider) && !contains(order, provider))
                order.push_back(provider);

        // The provider that worked last time goes first.
        if (stored.has_value() && stored->complete)
            if (const auto found = std::find(order.begin(), order.end(), stored->provider); found != order.end())
                std::rotate(order.begin(), found, found + 1);
    }
    order.push_back(ExecutionProvider::cpu);
    return order;
}

std::vector<ExecutionProvider> ProviderSelector::getTryOrder(const juce::String& key, AccelerationMode mode,
                                                             const Environment& environment,
                                                             const io::AccelerationCache& cache)
{
    if (mode == AccelerationMode::cpuOnly || !environment.gpuAvailable || !io::AccelerationCache::isValidKey(key))
        return getTryOrder(mode, environment, std::nullopt);

    std::optional<ProviderDecision> stored;
    if (const auto raw = cache.readDecision(key); raw.has_value())
        if (auto decision = ProviderDecision::fromVar(*raw);
            decision.has_value() && decision->runtimeVersion == environment.runtimeVersion)
            stored = std::move(decision);
    return getTryOrder(mode, environment, stored);
}

void ProviderSelector::recordTrying(const juce::String& key, ExecutionProvider provider,
                                    const juce::String& runtimeVersion, const io::AccelerationCache& cache)
{
    if (provider == ExecutionProvider::cpu || !io::AccelerationCache::isValidKey(key))
        return;
    auto decision = loadOrStart(key, runtimeVersion, cache);
    decision.testing = provider;
    store(cache, key, decision, false);
}

void ProviderSelector::recordAbandoned(const juce::String& key, const juce::String& runtimeVersion,
                                       const io::AccelerationCache& cache)
{
    if (!io::AccelerationCache::isValidKey(key))
        return;
    auto decision = loadOrStart(key, runtimeVersion, cache);
    if (!decision.testing.has_value())
        return;
    decision.testing.reset();
    store(cache, key, decision, false);
}

juce::Result ProviderSelector::recordSuccess(const juce::String& key, ExecutionProvider provider,
                                             const juce::String& runtimeVersion, const io::AccelerationCache& cache)
{
    if (!io::AccelerationCache::isValidKey(key))
        return juce::Result::ok();
    auto decision = loadOrStart(key, runtimeVersion, cache);
    decision.testing.reset();
    decision.provider = provider;
    decision.complete = true;
    decision.badProviders.erase(std::remove(decision.badProviders.begin(), decision.badProviders.end(), provider),
                                decision.badProviders.end());
    CandidateResult result;
    result.provider = provider;
    result.accepted = true;
    decision.candidates.push_back(result);
    return store(cache, key, decision, true);
}

juce::Result ProviderSelector::recordFailure(const juce::String& key, ExecutionProvider provider,
                                             const juce::String& reason, const juce::String& runtimeVersion,
                                             const io::AccelerationCache& cache)
{
    if (!io::AccelerationCache::isValidKey(key))
        return juce::Result::ok();
    auto decision = loadOrStart(key, runtimeVersion, cache);
    decision.testing.reset();
    if (!contains(decision.badProviders, provider))
        decision.badProviders.push_back(provider);
    if (decision.provider == provider)
    {
        decision.provider = ExecutionProvider::cpu;
        decision.complete = false;
    }
    CandidateResult result;
    result.provider = provider;
    result.reason = reason;
    decision.candidates.push_back(result);
    return store(cache, key, decision, true);
}

} // namespace gedit::ai
