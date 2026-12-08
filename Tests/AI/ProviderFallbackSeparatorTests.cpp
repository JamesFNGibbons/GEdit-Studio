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

#include "AI/Separation/ProviderFallbackSeparator.h"

#include "Core/Jobs/Job.h"

#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace gedit::ai
{

namespace
{
/** How a fake provider misbehaves. */
struct Behaviour
{
    bool failCreate = false;   // the session can't be created
    bool quietlyOnCpu = false; // ONNX Runtime put it on the CPU
    bool notANumber = false;   // its output has a NaN
    bool silent = false;       // its output is all zeros
    bool loud = false;         // its output is far louder than the mix
    bool failRun = false;      // the run fails before anything is written
    int failAfterWrites = -1;  // the run fails after this many writes (-1: never)
};

/** Vocals = 0.3 x the mix, instrumental = 0.7 x, streamed in blocks of `blockSize`, or broken as
    `behaviour` says. */
class FakeSeparator final : public Separator
{
public:
    FakeSeparator(Behaviour behaviourToUse, juce::String description, int block)
        : behaviour(behaviourToUse),
          providerDescription(std::move(description)),
          blockSize(block)
    {
    }

    juce::String getModelId() const override { return "fake"; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<Stem> getStems() const override { return {Stem::vocals, Stem::instrumental}; }
    juce::String getProviderDescription() const override { return providerDescription; }

    juce::Result separate(const juce::AudioBuffer<float>&, std::vector<juce::AudioBuffer<float>>&,
                          const std::atomic<bool>*, const Progress&) override
    {
        return juce::Result::fail("Only streams.");
    }

    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress&) override
    {
        juce::AudioBuffer<float> block(2, blockSize);
        std::vector<juce::AudioBuffer<float>> stems(2, juce::AudioBuffer<float>(2, blockSize));
        int writes = 0;
        for (int position = 0; position < length;)
        {
            if (cancel != nullptr && cancel->load())
                return core::Job::cancelledResult();
            const auto count = juce::jmin(length - position, blockSize);
            if (const auto read = readMix(block, 0, count); read.failed())
                return read;
            if (behaviour.failRun)
                return juce::Result::fail("The GPU device was lost.");
            if (writes == behaviour.failAfterWrites)
                return juce::Result::fail("The GPU device was lost part-way.");

            for (int s = 0; s < 2; ++s)
                for (int c = 0; c < 2; ++c)
                {
                    stems[static_cast<size_t>(s)].copyFrom(c, 0, block, c, 0, count);
                    stems[static_cast<size_t>(s)].applyGain(c, 0, count, s == 0 ? 0.3f : 0.7f);
                    if (behaviour.loud)
                        stems[static_cast<size_t>(s)].applyGain(c, 0, count, 10.0f);
                    if (behaviour.silent)
                        stems[static_cast<size_t>(s)].clear(c, 0, count);
                }
            if (behaviour.notANumber)
                stems[1].setSample(1, count / 2, std::numeric_limits<float>::quiet_NaN());

            if (const auto written = writeStems(stems, 0, count); written.failed())
                return written;
            ++writes;
            position += count;
        }
        return juce::Result::ok();
    }

private:
    const Behaviour behaviour;
    const juce::String providerDescription;
    const int blockSize;
};

juce::String describe(ExecutionProvider provider)
{
    switch (provider)
    {
        case ExecutionProvider::webGpu: return "WebGPU";
        case ExecutionProvider::coreml: return "CoreML";
        case ExecutionProvider::cpu: break;
    }
    return "CPU";
}

/** Noise with a slow swell. */
juce::AudioBuffer<float> makeMix(int length)
{
    juce::AudioBuffer<float> mix(2, length);
    juce::Random random(7);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            mix.setSample(c, i,
                          (random.nextFloat() * 2.0f - 1.0f) * (0.1f + 0.4f * static_cast<float>(i % 900) / 900.0f));
    return mix;
}

/** One run's record: what the hooks heard and what was written. */
struct Run
{
    std::map<ExecutionProvider, Behaviour> behaviours;
    std::vector<ExecutionProvider> made, failed, succeeded, abandoned, tried;
    std::vector<std::pair<SeparationPhase, ExecutionProvider>> phases;
    std::optional<std::int64_t> footprint;                     // what the footprint probe says
    std::map<ExecutionProvider, std::int64_t> footprintGrowth; // added when a session is made
    std::int64_t budget = 0;

    std::unique_ptr<ProviderFallbackSeparator> makeSeparator(std::vector<ExecutionProvider> order)
    {
        ProviderFallbackSeparator::Hooks hooks;
        hooks.phaseChanged = [this](SeparationPhase phase, ExecutionProvider p) { phases.emplace_back(phase, p); };
        hooks.trying = [this](ExecutionProvider p) { tried.push_back(p); };
        hooks.succeeded = [this](ExecutionProvider p) { succeeded.push_back(p); };
        hooks.failed = [this](ExecutionProvider p, const juce::String&) { failed.push_back(p); };
        hooks.abandoned = [this](ExecutionProvider p) { abandoned.push_back(p); };
        hooks.footprint = [this] { return footprint; };
        hooks.footprintBudget = [this] { return budget; };

        auto make = [this](ExecutionProvider provider, std::unique_ptr<Separator>& separator)
        {
            made.push_back(provider);
            const auto behaviour = behaviours[provider];
            if (behaviour.failCreate)
                return juce::Result::fail("The session couldn't be created.");
            if (footprint.has_value())
                *footprint += footprintGrowth[provider];
            separator = std::make_unique<FakeSeparator>(
                behaviour, behaviour.quietlyOnCpu ? juce::String("CPU") : describe(provider),
                provider == ExecutionProvider::cpu ? 777 : 1000);
            return juce::Result::ok();
        };
        return std::make_unique<ProviderFallbackSeparator>(std::move(order), std::move(make), std::move(hooks), "fake",
                                                           44100.0,
                                                           std::vector<Stem>{Stem::vocals, Stem::instrumental});
    }
};

/** Runs `separator` over `mix`, reading it once in order and collecting what is written. */
struct Output
{
    juce::Result result = juce::Result::ok();
    std::vector<juce::AudioBuffer<float>> stems;
    int samplesRead = 0;
    int samplesWritten = 0;
};

Output runOver(Separator& separator, const juce::AudioBuffer<float>& mix, const std::atomic<bool>* cancel = nullptr)
{
    Output out;
    const auto length = mix.getNumSamples();
    out.stems.assign(2, juce::AudioBuffer<float>(2, length));
    for (auto& stem : out.stems)
        stem.clear();

    const Separator::MixReader read = [&out, &mix, length](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        const auto available = juce::jlimit(0, count, length - out.samplesRead);
        for (int c = 0; c < 2; ++c)
        {
            if (available > 0)
                dest.copyFrom(c, destStart, mix, c, out.samplesRead, available);
            if (available < count)
                dest.clear(c, destStart + available, count - available);
        }
        out.samplesRead += available;
        return juce::Result::ok();
    };
    const Separator::StemWriter write =
        [&out, length](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int count)
    {
        if (count > length - out.samplesWritten || blocks.size() != 2)
            return juce::Result::fail("Too much audio.");
        for (size_t s = 0; s < 2; ++s)
            for (int c = 0; c < 2; ++c)
                out.stems[s].copyFrom(c, out.samplesWritten, blocks[s], c, start, count);
        out.samplesWritten += count;
        return juce::Result::ok();
    };
    out.result = separator.separateStream(length, read, write, cancel, {});
    return out;
}

/** Samples of `out` that differ from 0.3 x / 0.7 x the mix. */
int countWrong(const Output& out, const juce::AudioBuffer<float>& mix)
{
    int wrong = 0;
    for (size_t s = 0; s < 2; ++s)
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < mix.getNumSamples(); ++i)
            {
                const auto want = mix.getSample(c, i) * (s == 0 ? 0.3f : 0.7f);
                if (!juce::exactlyEqual(out.stems[s].getSample(c, i), want))
                    ++wrong;
            }
    return wrong;
}
} // namespace

class ProviderFallbackSeparatorTests : public juce::UnitTest
{
public:
    ProviderFallbackSeparatorTests() : juce::UnitTest("ProviderFallbackSeparator", "GEdit") {}

    void runTest() override
    {
        using Order = std::vector<ExecutionProvider>;
        const auto webGpu = ExecutionProvider::webGpu;
        const auto coreml = ExecutionProvider::coreml;
        const auto cpu = ExecutionProvider::cpu;
        const Order gpuFirst{webGpu, coreml, cpu};
        const auto mix = makeMix(10000);

        beginTest("The output check passes a sound separation and catches NaN, silence and loudness");
        {
            std::vector<juce::AudioBuffer<float>> stems(2, juce::AudioBuffer<float>(2, mix.getNumSamples()));
            const auto reset = [&]
            {
                for (size_t s = 0; s < 2; ++s)
                {
                    stems[s].makeCopyOf(mix);
                    stems[s].applyGain(s == 0 ? 0.3f : 0.7f);
                }
            };
            reset();
            expect(OutputCheck::check(mix, 0, stems, 0, mix.getNumSamples()).isEmpty());

            stems[0].setSample(0, 5, std::numeric_limits<float>::infinity());
            expect(OutputCheck::check(mix, 0, stems, 0, mix.getNumSamples()).isNotEmpty());

            reset();
            stems[1].applyGain(5.0f); // 3.5 x the mix: 12 x its energy
            expect(OutputCheck::check(mix, 0, stems, 0, mix.getNumSamples()).isNotEmpty());

            for (auto& stem : stems)
                stem.clear();
            expect(OutputCheck::check(mix, 0, stems, 0, mix.getNumSamples()).isNotEmpty());

            // A silent mix with silent stems is fine; one stem silent on a real mix is fine too.
            juce::AudioBuffer<float> quiet(2, 100);
            quiet.clear();
            std::vector<juce::AudioBuffer<float>> quietStems(2, quiet);
            expect(OutputCheck::check(quiet, 0, quietStems, 0, 100).isEmpty());
            reset();
            stems[0].clear();
            expect(OutputCheck::check(mix, 0, stems, 0, mix.getNumSamples()).isEmpty());
        }

        beginTest("All well: WebGPU is used, checked once and recorded");
        {
            Run run;
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix);
            expect(out.result.wasOk(), out.result.getErrorMessage());
            expectEquals(countWrong(out, mix), 0);
            expect(run.made == Order{webGpu});
            expect(run.succeeded == Order{webGpu});
            expect(run.failed.empty());
            expect(run.abandoned.empty());
            expect(separator->getProvider() == webGpu);
            expect(run.phases.front().first == SeparationPhase::preparing);
            expect(run.phases.back() == std::make_pair(SeparationPhase::separating, webGpu));
        }

        beginTest("WebGPU can't be created: Core ML is used");
        {
            Run run;
            run.behaviours[webGpu].failCreate = true;
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix);
            expect(out.result.wasOk(), out.result.getErrorMessage());
            expectEquals(countWrong(out, mix), 0);
            expect(run.made == Order{webGpu, coreml});
            expect(run.failed == Order{webGpu});
            expect(run.succeeded == Order{coreml});
            expect(separator->getFailedProviders() == Order{webGpu});
        }

        beginTest("WebGPU gives NaN, Core ML fails to run: the CPU, reading the mix once, writing only its own output");
        {
            Run run;
            run.behaviours[webGpu].notANumber = true;
            run.behaviours[coreml].failRun = true;
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix);
            expect(out.result.wasOk(), out.result.getErrorMessage());
            expectEquals(countWrong(out, mix), 0);
            expectEquals(out.samplesRead, mix.getNumSamples());
            expectEquals(out.samplesWritten, mix.getNumSamples());
            expect(run.made == Order{webGpu, coreml, cpu});
            expect(run.failed == Order{webGpu, coreml});
            expect(run.tried == Order{webGpu, coreml});
            expect(run.succeeded.empty()); // the CPU isn't checked
            expect(separator->getProvider() == cpu);
        }

        beginTest("Silent or too-loud GPU output, or a GPU session put on the CPU, fall back");
        {
            for (const auto broken : {0, 1, 2})
            {
                Run run;
                if (broken == 0)
                    run.behaviours[webGpu].silent = true;
                else if (broken == 1)
                    run.behaviours[webGpu].loud = true;
                else
                    run.behaviours[webGpu].quietlyOnCpu = true;
                auto separator = run.makeSeparator(gpuFirst);
                const auto out = runOver(*separator, mix);
                expect(out.result.wasOk(), out.result.getErrorMessage());
                expectEquals(countWrong(out, mix), 0);
                expect(run.failed == Order{webGpu});
                expect(run.succeeded == Order{coreml});
            }
        }

        beginTest("A GPU session over the memory budget falls back");
        {
            Run run;
            run.footprint = std::int64_t{1} << 30;
            run.budget = std::int64_t{3} << 30;
            run.footprintGrowth[webGpu] = std::int64_t{5} << 30;
            run.footprintGrowth[coreml] = std::int64_t{1} << 30;
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix);
            expect(out.result.wasOk(), out.result.getErrorMessage());
            expect(run.failed == Order{webGpu});
            expect(run.succeeded == Order{coreml});
        }

        beginTest("A GPU failing part-way asks for a restart; the next attempt skips it");
        {
            Run run;
            run.behaviours[webGpu].failAfterWrites = 3;
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix);
            expect(ProviderFallbackSeparator::isRestartResult(out.result));
            expect(ProviderFallbackSeparator::getUserMessage(out.result).isNotEmpty());
            expect(!ProviderFallbackSeparator::getUserMessage(out.result).startsWith("["));
            expect(run.succeeded == Order{webGpu});
            expect(run.failed == Order{webGpu});

            // The caller starts again without it (the job takes failed providers out of the order).
            auto again = run.makeSeparator(Order{coreml, cpu});
            const auto second = runOver(*again, mix);
            expect(second.result.wasOk(), second.result.getErrorMessage());
            expectEquals(countWrong(second, mix), 0);
            expect(run.succeeded == Order{webGpu, coreml});
        }

        beginTest("Every GPU failing leaves the CPU; the CPU's own failure is returned as it is");
        {
            Run run;
            run.behaviours[webGpu].failCreate = true;
            run.behaviours[coreml].failCreate = true;
            run.behaviours[cpu].failRun = true;
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix);
            expect(out.result.failed());
            expect(!ProviderFallbackSeparator::isRestartResult(out.result));
            expect(run.failed == Order{webGpu, coreml});
        }

        beginTest("Cancelling while a GPU is checked gives up on it without marking it bad");
        {
            Run run;
            std::atomic<bool> cancel{true};
            auto separator = run.makeSeparator(gpuFirst);
            const auto out = runOver(*separator, mix, &cancel);
            expect(core::Job::isCancelledResult(out.result));
            expect(run.failed.empty());
            expect(run.tried == run.abandoned);
        }
    }
};

static ProviderFallbackSeparatorTests providerFallbackSeparatorTests;

} // namespace gedit::ai
