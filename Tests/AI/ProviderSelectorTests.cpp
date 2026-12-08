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

#include "AI/InferenceSession.h"
#include "AI/ProviderSelector.h"
#include "Core/Jobs/Job.h"
#include "IO/AccelerationCache.h"
#include "IO/AppSettings.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gedit::ai
{

namespace
{
constexpr std::int64_t gigabyte = std::int64_t{1024} * 1024 * 1024;
const juce::String modelKey = "560ef7646b40c0ed4ae958caacba4fcdc17f08649f8fd56034e5895a7e26ecae";

/** A reference output, and the same with a small or a large difference. */
std::vector<float> makeOutput(float offset)
{
    std::vector<float> values(1000);
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = std::sin(static_cast<float>(i) * 0.05f) + offset;
    return values;
}

BenchmarkMeasurement makeMeasurement(ExecutionProvider provider, double seconds, float offset = 0.0f,
                                     std::int64_t growth = 0)
{
    BenchmarkMeasurement measured;
    measured.provider = provider;
    measured.seconds = seconds;
    measured.footprintGrowthBytes = growth;
    measured.output = makeOutput(offset);
    return measured;
}

BenchmarkMeasurement makeFailure(ExecutionProvider provider, const juce::String& message)
{
    BenchmarkMeasurement measured;
    measured.provider = provider;
    measured.result = juce::Result::fail(message);
    return measured;
}

/** A fake Measure: returns the measurement set for each provider and counts the calls. */
struct FakeMeasure
{
    std::map<ExecutionProvider, BenchmarkMeasurement> results;
    std::map<ExecutionProvider, int> calls;

    ProviderSelector::Measure get()
    {
        return [this](ExecutionProvider provider)
        {
            ++calls[provider];
            const auto found = results.find(provider);
            return found != results.end() ? found->second : makeFailure(provider, "Not set up");
        };
    }

    int getTotalCalls() const
    {
        int total = 0;
        for (const auto& [provider, count] : calls)
            total += count;
        return total;
    }
};

ProviderSelector::Environment makeEnvironment(bool gpuAvailable = true)
{
    ProviderSelector::Environment environment;
    environment.gpuAvailable = gpuAvailable;
    environment.gpuCandidates = {ExecutionProvider::webGpu, ExecutionProvider::coreml};
    environment.runtimeVersion = "1.32.0";
    environment.memoryCheck = [] { return juce::Result::ok(); };
    environment.canRunCpuReference = [] { return true; };
    return environment;
}

juce::File makeTempFolder()
{
    auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                      .getChildFile("GEditProviderSelectorTests")
                      .getChildFile(juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
    folder.deleteRecursively();
    return folder;
}

std::map<std::string, std::string> toMap(const ProviderOptionList& list) { return {list.begin(), list.end()}; }
} // namespace

class ProviderSelectorTests : public juce::UnitTest
{
public:
    ProviderSelectorTests() : juce::UnitTest("ProviderSelector", "GEdit") {}

    void runTest() override
    {
        testProviderOptions();
        testAvailability();
        testDecisionCache();
        testJudgeAndPick();
        testChoose();
        testFootprintBudget();
        testGpuFirst();
    }

private:
    void testProviderOptions()
    {
        beginTest("Provider names are the ones SessionOptionsAppendExecutionProvider and the runtime use");
        {
            expectEquals(juce::String(getExecutionProviderName(ExecutionProvider::webGpu)), juce::String("WebGPU"));
            expectEquals(juce::String(getExecutionProviderName(ExecutionProvider::coreml)), juce::String("CoreML"));
            expectEquals(juce::String(getExecutionProviderRegisteredName(ExecutionProvider::webGpu)),
                         juce::String("WebGpuExecutionProvider"));
            expectEquals(juce::String(getExecutionProviderRegisteredName(ExecutionProvider::coreml)),
                         juce::String("CoreMLExecutionProvider"));
            expectEquals(juce::String(getExecutionProviderRegisteredName(ExecutionProvider::cpu)),
                         juce::String("CPUExecutionProvider"));
        }

        beginTest("Core ML on the GPU: CPUAndGPU, ML Program and a model cache");
        {
            const auto cache = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("CoreMLCache");
            const auto options = InferenceOptions::forLargeGpuModel(ExecutionProvider::coreml, cache);
            expect(options.preferredProvider == ExecutionProvider::coreml);
            expect(options.allowPartialOffload);
            expect(!options.tryWholeModelFirst);
            expect(!options.useCpuMemoryArena);

            const auto list = getExecutionProviderOptions(ExecutionProvider::coreml, options);
            expectEquals(static_cast<int>(list.size()), 3);
            const auto keys = toMap(list);
            expect(keys.at("MLComputeUnits") == "CPUAndGPU");
            expect(keys.at("ModelFormat") == "MLProgram");
            expect(keys.at("ModelCacheDirectory") == cache.getFullPathName().toStdString());
        }

        beginTest("Core ML by default: ALL, ML Program, no cache");
        {
            const InferenceOptions options;
            const auto keys = toMap(getExecutionProviderOptions(ExecutionProvider::coreml, options));
            expectEquals(static_cast<int>(keys.size()), 2);
            expect(keys.at("MLComputeUnits") == "ALL");
            expect(keys.at("ModelFormat") == "MLProgram");
            expect(keys.count("ModelCacheDirectory") == 0);
        }

        beginTest("WebGPU: NCHW and graph capture off");
        {
            const auto options = InferenceOptions::forLargeGpuModel(ExecutionProvider::webGpu, {});
            expect(options.preferredProvider == ExecutionProvider::webGpu);
            const auto list = getExecutionProviderOptions(ExecutionProvider::webGpu, options);
            expectEquals(static_cast<int>(list.size()), 2);
            const auto keys = toMap(list);
            expect(keys.at("preferredLayout") == "NCHW");
            expect(keys.at("enableGraphCapture") == "0");

            auto nhwc = options;
            nhwc.webGpuPreferredLayout = WebGpuLayout::nhwc;
            nhwc.webGpuGraphCapture = true;
            const auto changed = toMap(getExecutionProviderOptions(ExecutionProvider::webGpu, nhwc));
            expect(changed.at("preferredLayout") == "NHWC");
            expect(changed.at("enableGraphCapture") == "1");
        }

        beginTest("The CPU takes no provider options, and forLargeGpuModel(cpu) is forLargeCpuModel()");
        {
            expect(getExecutionProviderOptions(ExecutionProvider::cpu, InferenceOptions()).empty());
            const auto options = InferenceOptions::forLargeGpuModel(ExecutionProvider::cpu, {});
            expect(options.preferredProvider == ExecutionProvider::cpu);
            expect(!options.allowPartialOffload);
            expect(options.useDeviceAllocatorForInitializers);
        }
    }

    void testAvailability()
    {
        beginTest("GPU acceleration needs Apple Silicon and WebGPU or Core ML");
        {
            const juce::StringArray both{"WebGpuExecutionProvider", "CoreMLExecutionProvider", "CPUExecutionProvider"};
            const juce::StringArray cpuOnly{"CPUExecutionProvider"};
            expect(isGpuAccelerationAvailable(true, both));
            expect(isGpuAccelerationAvailable(true, {"CoreMLExecutionProvider"}));
            expect(isGpuAccelerationAvailable(true, {"WebGpuExecutionProvider"}));
            expect(!isGpuAccelerationAvailable(false, both));
            expect(!isGpuAccelerationAvailable(true, cpuOnly));
            expect(!isGpuAccelerationAvailable(true, {}));

            if (!isGpuAccelerationAvailable())
                expect(getGpuCandidates().empty());
            logMessage(juce::String("GPU acceleration on this computer: ") +
                       (isGpuAccelerationAvailable() ? "yes" : "no"));
        }

        beginTest("The acceleration setting is stored as text and read back");
        {
            expect(AccelerationSettings::fromString("automatic") == AccelerationMode::automatic);
            expect(AccelerationSettings::fromString("cpuOnly") == AccelerationMode::cpuOnly);
            expect(!AccelerationSettings::fromString("gpu").has_value());
            expectEquals(AccelerationSettings::toString(AccelerationMode::cpuOnly), juce::String("cpuOnly"));

            const auto folder = makeTempFolder();
            {
                io::AppSettings settings(folder.getChildFile("test.settings"));
                AccelerationSettings::set(settings, AccelerationMode::cpuOnly);
                expectEquals(settings.getString(AccelerationSettings::key), juce::String("cpuOnly"));
                expect(AccelerationSettings::get(settings) == AccelerationMode::cpuOnly);

                AccelerationSettings::set(settings, AccelerationMode::automatic);
                expectEquals(settings.getString(AccelerationSettings::key), juce::String("automatic"));
                // Never automatic where the GPU can't be used.
                expect(AccelerationSettings::get(settings) ==
                       (isGpuAccelerationAvailable() ? AccelerationMode::automatic : AccelerationMode::cpuOnly));
            }
            folder.deleteRecursively();
        }
    }

    void testDecisionCache()
    {
        beginTest("A decision round-trips through the cache");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);

            ProviderDecision decision;
            decision.provider = ExecutionProvider::webGpu;
            decision.runtimeVersion = "1.32.0";
            decision.complete = true;
            decision.badProviders = {ExecutionProvider::coreml};
            CandidateResult cpu;
            cpu.provider = ExecutionProvider::cpu;
            cpu.accepted = true;
            cpu.seconds = 9.5;
            CandidateResult gpu;
            gpu.provider = ExecutionProvider::webGpu;
            gpu.accepted = true;
            gpu.seconds = 2.25;
            gpu.footprintGrowthBytes = 2 * gigabyte;
            gpu.error = 0.01;
            CandidateResult coreml;
            coreml.provider = ExecutionProvider::coreml;
            coreml.reason = "Core ML failed";
            decision.candidates = {cpu, gpu, coreml};

            expect(cache.writeDecision(modelKey, decision.toVar()).wasOk());
            expect(cache.getDecisionFile(modelKey).existsAsFile());

            const auto stored = ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache);
            expect(stored.has_value());
            if (stored.has_value())
            {
                expect(stored->provider == ExecutionProvider::webGpu);
                expect(stored->complete);
                expect(!stored->testing.has_value());
                expectEquals(static_cast<int>(stored->badProviders.size()), 1);
                expect(stored->badProviders.front() == ExecutionProvider::coreml);
                expectEquals(static_cast<int>(stored->candidates.size()), 3);
                if (stored->candidates.size() == 3)
                {
                    expect(stored->candidates[1].provider == ExecutionProvider::webGpu);
                    expect(stored->candidates[1].accepted);
                    expectWithinAbsoluteError(stored->candidates[1].seconds, 2.25, 1.0e-9);
                    expectEquals(stored->candidates[1].footprintGrowthBytes, 2 * gigabyte);
                    expectWithinAbsoluteError(stored->candidates[1].error, 0.01, 1.0e-9);
                    expect(!stored->candidates[2].accepted);
                    expectEquals(stored->candidates[2].reason, juce::String("Core ML failed"));
                }
            }

            // Another ONNX Runtime decides again; an unfinished decision isn't a decision.
            expect(!ProviderSelector::getStoredDecision(modelKey, "1.33.0", cache).has_value());
            decision.complete = false;
            decision.testing = ExecutionProvider::coreml;
            expect(cache.writeDecision(modelKey, decision.toVar()).wasOk());
            expect(!ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache).has_value());
            const auto raw = cache.readDecision(modelKey);
            expect(raw.has_value());
            if (raw.has_value())
            {
                const auto unfinished = ProviderDecision::fromVar(*raw);
                expect(unfinished.has_value() && unfinished->testing == ExecutionProvider::coreml);
            }

            // Re-test forgets the decision and the Core ML cache.
            const auto coreMLFolder = cache.getCoreMLCacheFolder(modelKey);
            expect(coreMLFolder.createDirectory().wasOk());
            ModelInfo model;
            model.id = "bs-roformer-sw";
            model.sha256 = modelKey;
            expectEquals(ProviderSelector::getCacheKey(model), modelKey);
            expect(ProviderSelector::forget(model, cache).wasOk());
            expect(!cache.getDecisionFile(modelKey).exists());
            expect(!coreMLFolder.exists());
            expect(!cache.readDecision(modelKey).has_value());

            folder.deleteRecursively();
        }

        beginTest("Cache keys are safe file names");
        {
            ModelInfo model;
            model.id = "my model/../v2";
            expectEquals(ProviderSelector::getCacheKey(model), juce::String("model-my_model____v2"));
            expect(io::AccelerationCache::isValidKey(ProviderSelector::getCacheKey(model)));
            expect(!io::AccelerationCache::isValidKey("../escape"));
            expect(!io::AccelerationCache::isValidKey({}));

            const io::AccelerationCache cache(makeTempFolder());
            expect(cache.writeDecision("../escape", ProviderDecision().toVar()).failed());
            expect(!cache.readDecision("../escape").has_value());
        }
    }

    void testJudgeAndPick()
    {
        const BenchmarkLimits limits;
        const auto cpu = makeMeasurement(ExecutionProvider::cpu, 10.0);

        beginTest("A faster GPU run that matches the CPU is accepted");
        {
            const auto result =
                ProviderSelector::judge(makeMeasurement(ExecutionProvider::webGpu, 2.0, 0.001f), &cpu, limits);
            expect(result.accepted, result.reason);
            expect(result.error >= 0.0 && result.error < limits.tolerance);
        }

        beginTest("Over budget, mismatched, failed or slower candidates are rejected");
        {
            const auto overBudget = ProviderSelector::judge(
                makeMeasurement(ExecutionProvider::webGpu, 1.0, 0.0f, 4 * gigabyte), &cpu, limits);
            expect(!overBudget.accepted);
            expect(overBudget.reason.contains("memory"));

            const auto mismatched =
                ProviderSelector::judge(makeMeasurement(ExecutionProvider::coreml, 1.0, 3.0f), &cpu, limits);
            expect(!mismatched.accepted);
            expect(mismatched.error > limits.tolerance);

            const auto failed =
                ProviderSelector::judge(makeFailure(ExecutionProvider::coreml, "Compile failed"), &cpu, limits);
            expect(!failed.accepted);
            expectEquals(failed.reason, juce::String("Compile failed"));

            const auto slower = ProviderSelector::judge(makeMeasurement(ExecutionProvider::webGpu, 12.0), &cpu, limits);
            expect(!slower.accepted);

            auto wrongSize = makeMeasurement(ExecutionProvider::webGpu, 1.0);
            wrongSize.output.resize(10);
            expect(!ProviderSelector::judge(wrongSize, &cpu, limits).accepted);

            auto notANumber = makeMeasurement(ExecutionProvider::webGpu, 1.0);
            notANumber.output[5] = std::numeric_limits<float>::quiet_NaN();
            expect(!ProviderSelector::judge(notANumber, &cpu, limits).accepted);
        }

        beginTest("Without a CPU reference a candidate is judged on its run and memory only");
        {
            expect(ProviderSelector::judge(makeMeasurement(ExecutionProvider::webGpu, 50.0), nullptr, limits).accepted);
            expect(!ProviderSelector::judge(makeMeasurement(ExecutionProvider::webGpu, 1.0, 0.0f, 5 * gigabyte),
                                            nullptr, limits)
                        .accepted);
        }

        beginTest("The fastest accepted candidate wins, else the CPU");
        {
            CandidateResult a, b, c;
            a.provider = ExecutionProvider::cpu;
            a.accepted = true;
            a.seconds = 10.0;
            b.provider = ExecutionProvider::webGpu;
            b.accepted = true;
            b.seconds = 3.0;
            c.provider = ExecutionProvider::coreml;
            c.accepted = false;
            c.seconds = 1.0; // fastest, but rejected
            expect(ProviderSelector::pick({a, b, c}) == ExecutionProvider::webGpu);
            c.accepted = true;
            expect(ProviderSelector::pick({a, b, c}) == ExecutionProvider::coreml);
            expect(ProviderSelector::pick({}) == ExecutionProvider::cpu);
            b.accepted = false;
            c.accepted = false;
            expect(ProviderSelector::pick({b, c}) == ExecutionProvider::cpu);
        }
    }

    void testChoose()
    {
        const BenchmarkLimits limits;

        beginTest("Automatic: benchmarks once, picks the fastest valid GPU and caches it");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 4.0, 0.002f);
            fake.results[ExecutionProvider::coreml] = makeMeasurement(ExecutionProvider::coreml, 2.0, 0.001f);

            std::vector<double> progress;
            ProviderSelector::Choice choice;
            const auto result = ProviderSelector::choose(
                modelKey, AccelerationMode::automatic, makeEnvironment(), cache, fake.get(), limits, nullptr,
                [&progress](double p) { progress.push_back(p); }, choice);
            expect(result.wasOk(), result.getErrorMessage());
            expect(choice.provider == ExecutionProvider::coreml);
            expect(choice.benchmarked);
            expect(!choice.fromCache);
            expectEquals(fake.calls[ExecutionProvider::cpu], 1);
            expectEquals(fake.calls[ExecutionProvider::webGpu], 1);
            expectEquals(fake.calls[ExecutionProvider::coreml], 1);
            expect(!progress.empty() && progress.front() <= 0.0);
            expect(!progress.empty() && progress.back() >= 1.0);

            const auto stored = ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache);
            expect(stored.has_value() && stored->provider == ExecutionProvider::coreml);

            // The second time comes from the cache: nothing is measured.
            FakeMeasure again;
            ProviderSelector::Choice cached;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, makeEnvironment(), cache,
                                            again.get(), limits, nullptr, {}, cached)
                       .wasOk());
            expect(cached.provider == ExecutionProvider::coreml);
            expect(cached.fromCache);
            expect(!cached.benchmarked);
            expectEquals(again.getTotalCalls(), 0);

            // Unless ONNX Runtime has changed.
            auto newer = makeEnvironment();
            newer.runtimeVersion = "1.33.0";
            ProviderSelector::Choice redone;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, newer, cache, fake.get(), limits,
                                            nullptr, {}, redone)
                       .wasOk());
            expect(redone.benchmarked);
            folder.deleteRecursively();
        }

        beginTest("Rejected candidates leave the CPU; a failed one is marked bad");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);
            fake.results[ExecutionProvider::webGpu] =
                makeMeasurement(ExecutionProvider::webGpu, 1.0, 0.0f, 6 * gigabyte); // over budget
            fake.results[ExecutionProvider::coreml] = makeFailure(ExecutionProvider::coreml, "Compile failed");

            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, makeEnvironment(), cache, fake.get(),
                                            limits, nullptr, {}, choice)
                       .wasOk());
            expect(choice.provider == ExecutionProvider::cpu);
            expect(choice.benchmarked);

            const auto stored = ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache);
            expect(stored.has_value());
            if (stored.has_value())
            {
                expect(stored->provider == ExecutionProvider::cpu);
                expectEquals(static_cast<int>(stored->badProviders.size()), 1);
                expect(!stored->badProviders.empty() && stored->badProviders.front() == ExecutionProvider::coreml);
            }
            folder.deleteRecursively();
        }

        beginTest("A mismatched GPU result is rejected even when it is fastest");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 1.0, 5.0f);
            fake.results[ExecutionProvider::coreml] = makeMeasurement(ExecutionProvider::coreml, 6.0);

            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, makeEnvironment(), cache, fake.get(),
                                            limits, nullptr, {}, choice)
                       .wasOk());
            expect(choice.provider == ExecutionProvider::coreml);
            folder.deleteRecursively();
        }

        beginTest("CPU only skips the benchmark and reads nothing");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 1.0);

            bool progressed = false;
            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(
                       modelKey, AccelerationMode::cpuOnly, makeEnvironment(), cache, fake.get(), limits, nullptr,
                       [&progressed](double) { progressed = true; }, choice)
                       .wasOk());
            expect(choice.provider == ExecutionProvider::cpu);
            expect(!choice.benchmarked);
            expect(!choice.fromCache);
            expectEquals(fake.getTotalCalls(), 0);
            expect(!progressed);
            expect(!cache.getDecisionFile(modelKey).exists());
            folder.deleteRecursively();
        }

        beginTest("No GPU acceleration on this hardware: straight to the CPU, no benchmark");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 1.0);
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);

            bool progressed = false;
            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(
                       modelKey, AccelerationMode::automatic, makeEnvironment(false), cache, fake.get(), limits,
                       nullptr, [&progressed](double) { progressed = true; }, choice)
                       .wasOk());
            expect(choice.provider == ExecutionProvider::cpu);
            expect(!choice.benchmarked);
            expectEquals(fake.getTotalCalls(), 0);
            expect(!progressed);
            expect(!cache.getDecisionFile(modelKey).exists());

            // A stale decision for a GPU is ignored too.
            ProviderDecision old;
            old.provider = ExecutionProvider::webGpu;
            old.runtimeVersion = "1.32.0";
            old.complete = true;
            expect(cache.writeDecision(modelKey, old.toVar()).wasOk());
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, makeEnvironment(false), cache,
                                            fake.get(), limits, nullptr, {}, choice)
                       .wasOk());
            expect(choice.provider == ExecutionProvider::cpu);
            expectEquals(fake.getTotalCalls(), 0);
            folder.deleteRecursively();
        }

        beginTest("A provider that was being tested when the app died is marked bad and skipped");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);

            ProviderDecision crashed;
            crashed.runtimeVersion = "1.32.0";
            crashed.testing = ExecutionProvider::webGpu;
            expect(cache.writeDecision(modelKey, crashed.toVar()).wasOk());

            FakeMeasure fake;
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 1.0);
            fake.results[ExecutionProvider::coreml] = makeMeasurement(ExecutionProvider::coreml, 5.0);

            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, makeEnvironment(), cache, fake.get(),
                                            limits, nullptr, {}, choice)
                       .wasOk());
            expectEquals(fake.calls[ExecutionProvider::webGpu], 0);
            expect(choice.provider == ExecutionProvider::coreml);

            const auto stored = ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache);
            expect(stored.has_value());
            if (stored.has_value())
            {
                expect(!stored->testing.has_value());
                expect(!stored->badProviders.empty() && stored->badProviders.front() == ExecutionProvider::webGpu);
            }
            folder.deleteRecursively();
        }

        beginTest("Low memory between candidates stops the benchmark without remembering a decision");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 1.0);
            fake.results[ExecutionProvider::coreml] = makeMeasurement(ExecutionProvider::coreml, 2.0);

            auto environment = makeEnvironment();
            auto checks = std::make_shared<int>(0);
            environment.memoryCheck = [checks]
            {
                // Enough for the CPU reference and WebGPU, then short.
                return ++*checks <= 2 ? juce::Result::ok() : juce::Result::fail("Low memory");
            };

            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, environment, cache, fake.get(),
                                            limits, nullptr, {}, choice)
                       .wasOk());
            expectEquals(fake.calls[ExecutionProvider::coreml], 0);
            expect(choice.provider == ExecutionProvider::webGpu); // the best of what was measured, this time
            expect(!ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache).has_value());
            folder.deleteRecursively();
        }

        beginTest("Without memory for the CPU reference the GPU candidates are judged on their own");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            FakeMeasure fake;
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 3.0);
            fake.results[ExecutionProvider::coreml] =
                makeMeasurement(ExecutionProvider::coreml, 2.0, 0.0f, 5 * gigabyte);

            auto environment = makeEnvironment();
            environment.canRunCpuReference = [] { return false; };
            ProviderSelector::Choice choice;
            expect(ProviderSelector::choose(modelKey, AccelerationMode::automatic, environment, cache, fake.get(),
                                            limits, nullptr, {}, choice)
                       .wasOk());
            expectEquals(fake.calls[ExecutionProvider::cpu], 0);
            expect(choice.provider == ExecutionProvider::webGpu);
            folder.deleteRecursively();
        }

        beginTest("Cancelling during the benchmark returns the cancelled result");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            std::atomic<bool> cancel{false};
            FakeMeasure fake;
            fake.results[ExecutionProvider::cpu] = makeMeasurement(ExecutionProvider::cpu, 10.0);
            fake.results[ExecutionProvider::webGpu] = makeMeasurement(ExecutionProvider::webGpu, 1.0);
            auto inner = fake.get();
            const ProviderSelector::Measure cancelling = [&cancel, inner](ExecutionProvider provider)
            {
                cancel.store(true);
                return inner(provider);
            };

            ProviderSelector::Choice choice;
            const auto result = ProviderSelector::choose(modelKey, AccelerationMode::automatic, makeEnvironment(),
                                                         cache, cancelling, limits, &cancel, {}, choice);
            expect(core::Job::isCancelledResult(result));
            expect(!ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache).has_value());
            folder.deleteRecursively();
        }
    }

    void testFootprintBudget()
    {
        beginTest("The footprint budget is half of what is left, between 3 and 8 GB");
        {
            using Budget = FootprintBudget;
            // Unknown memory: the floor.
            expectEquals(Budget::compute(std::nullopt, std::nullopt), Budget::minimumBytes);
            expectEquals(Budget::compute(std::int64_t{0}, std::nullopt), Budget::minimumBytes);
            // 16 GB with the app at 1 GB: half of 15 GB = 7.5 GB, enough for WebGPU's 5.1 GB.
            expectEquals(Budget::compute(16 * gigabyte, 1 * gigabyte), 15 * gigabyte / 2);
            expect(Budget::compute(16 * gigabyte, 1 * gigabyte) > 5 * gigabyte);
            // An unknown footprint counts as nothing: half of 16 GB.
            expectEquals(Budget::compute(16 * gigabyte, std::nullopt), 8 * gigabyte);
            // 8 GB with 2 GB used: half of 6 is 3 GB, the floor anyway.
            expectEquals(Budget::compute(8 * gigabyte, 2 * gigabyte), Budget::minimumBytes);
            // Little left: never below the floor.
            expectEquals(Budget::compute(8 * gigabyte, 7 * gigabyte), Budget::minimumBytes);
            expectEquals(Budget::compute(8 * gigabyte, 20 * gigabyte), Budget::minimumBytes);
            // 64 GB: capped.
            expectEquals(Budget::compute(64 * gigabyte, 1 * gigabyte), Budget::maximumBytes);
            // This computer: always within the bounds.
            const auto here = Budget::forThisComputer();
            expect(here >= Budget::minimumBytes && here <= Budget::maximumBytes);
            expect(BenchmarkLimits::forThisComputer().footprintBudgetBytes >= Budget::minimumBytes);
        }
    }

    void testGpuFirst()
    {
        const auto webGpu = ExecutionProvider::webGpu;
        const auto coreml = ExecutionProvider::coreml;
        const auto cpu = ExecutionProvider::cpu;
        using Order = std::vector<ExecutionProvider>;

        beginTest("GPU first: WebGPU, then Core ML, then the CPU, unless cpuOnly or no GPU");
        {
            expect(ProviderSelector::getTryOrder(AccelerationMode::automatic, makeEnvironment(), std::nullopt) ==
                   Order{webGpu, coreml, cpu});
            expect(ProviderSelector::getTryOrder(AccelerationMode::cpuOnly, makeEnvironment(), std::nullopt) ==
                   Order{cpu});
            expect(ProviderSelector::getTryOrder(AccelerationMode::automatic, makeEnvironment(false), std::nullopt) ==
                   Order{cpu});

            auto onlyCoreML = makeEnvironment();
            onlyCoreML.gpuCandidates = {coreml};
            expect(ProviderSelector::getTryOrder(AccelerationMode::automatic, onlyCoreML, std::nullopt) ==
                   Order{coreml, cpu});
        }

        beginTest("GPU first: bad and crashed providers are skipped, the settled one goes first");
        {
            ProviderDecision decision;
            decision.runtimeVersion = "1.32.0";
            decision.badProviders = {webGpu};
            expect(ProviderSelector::getTryOrder(AccelerationMode::automatic, makeEnvironment(), decision) ==
                   Order{coreml, cpu});

            decision.badProviders.clear();
            decision.testing = coreml; // it was being tried when the app stopped
            expect(ProviderSelector::getTryOrder(AccelerationMode::automatic, makeEnvironment(), decision) ==
                   Order{webGpu, cpu});

            decision.testing.reset();
            decision.provider = coreml;
            decision.complete = true;
            expect(ProviderSelector::getTryOrder(AccelerationMode::automatic, makeEnvironment(), decision) ==
                   Order{coreml, webGpu, cpu});
        }

        beginTest("GPU first: outcomes are recorded and read back; old version 1 decisions are ignored");
        {
            const auto folder = makeTempFolder();
            const io::AccelerationCache cache(folder);
            const auto environment = makeEnvironment();
            const auto order = [&]
            { return ProviderSelector::getTryOrder(modelKey, AccelerationMode::automatic, environment, cache); };

            // A version 1 decision (the old benchmark chose the CPU for memory): ignored.
            {
                auto* object = new juce::DynamicObject();
                object->setProperty("format", 1);
                object->setProperty("provider", "cpu");
                object->setProperty("runtimeVersion", "1.32.0");
                object->setProperty("complete", true);
                juce::Array<juce::var> bad;
                bad.add("webGpu");
                object->setProperty("badProviders", bad);
                expect(cache.writeDecision(modelKey, juce::var(object)).wasOk());
            }
            expect(order() == Order{webGpu, coreml, cpu});

            // Trying WebGPU, then a crash: it is skipped next time.
            ProviderSelector::recordTrying(modelKey, webGpu, "1.32.0", cache);
            expect(order() == Order{coreml, cpu});

            // Trying it and giving up (cancelled) undoes that.
            ProviderSelector::recordAbandoned(modelKey, "1.32.0", cache);
            expect(order() == Order{webGpu, coreml, cpu});

            // WebGPU fails, Core ML works: Core ML first, WebGPU never again.
            ProviderSelector::recordTrying(modelKey, webGpu, "1.32.0", cache);
            expect(ProviderSelector::recordFailure(modelKey, webGpu, "Its output wasn't a number.", "1.32.0", cache)
                       .wasOk());
            ProviderSelector::recordTrying(modelKey, coreml, "1.32.0", cache);
            expect(ProviderSelector::recordSuccess(modelKey, coreml, "1.32.0", cache).wasOk());
            expect(order() == Order{coreml, cpu});

            const auto stored = ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache);
            expect(stored.has_value());
            if (stored.has_value())
            {
                expect(stored->provider == coreml);
                expect(stored->complete);
                expect(!stored->testing.has_value());
                expect(stored->badProviders == Order{webGpu});
            }

            // Core ML fails later: back to the CPU, not complete.
            expect(ProviderSelector::recordFailure(modelKey, coreml, "Failed part-way", "1.32.0", cache).wasOk());
            expect(order() == Order{cpu});
            expect(!ProviderSelector::getStoredDecision(modelKey, "1.32.0", cache).has_value());

            // Another ONNX Runtime: decided again.
            auto newer = environment;
            newer.runtimeVersion = "1.33.0";
            expect(ProviderSelector::getTryOrder(modelKey, AccelerationMode::automatic, newer, cache) ==
                   Order{webGpu, coreml, cpu});
            folder.deleteRecursively();
        }
    }
};

static ProviderSelectorTests providerSelectorTests;

} // namespace gedit::ai
