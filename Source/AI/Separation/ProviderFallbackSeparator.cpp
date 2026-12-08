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

#include "AI/ProviderSelector.h"
#include "Core/Jobs/Job.h"
#include "Core/MemoryGuard.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gedit::ai
{

namespace
{
/** Starts the message of a result that asks the caller to start the separation again. */
constexpr const char* restartMarker = "[restart] ";

juce::String formatGigabytes(std::int64_t bytes)
{
    return juce::String(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 1) + " GB";
}

bool isLowMemory(const juce::Result& result)
{
    return result.failed() && result.getErrorMessage() == core::MemoryGuard::getLowMemoryMessage();
}

/** The mean square of `count` samples of the first `numChannels` channels of `buffer` from `start`;
    clears `finite` (and returns 0) if any value isn't finite. */
double getMeanSquare(const juce::AudioBuffer<float>& buffer, int start, int numChannels, int count, bool& finite)
{
    double sum = 0.0;
    for (int c = 0; c < numChannels; ++c)
    {
        const auto* data = buffer.getReadPointer(c, start);
        for (int i = 0; i < count; ++i)
        {
            const auto value = static_cast<double>(data[i]);
            if (!std::isfinite(value))
            {
                finite = false;
                return 0.0;
            }
            sum += value * value;
        }
    }
    return sum / (static_cast<double>(count) * static_cast<double>(std::max(1, numChannels)));
}
} // namespace

//==============================================================================
juce::String OutputCheck::check(const juce::AudioBuffer<float>& mix, int mixStart,
                                const std::vector<juce::AudioBuffer<float>>& stems, int stemStart, int count)
{
    if (count <= 0)
        return {};
    if (stems.empty())
        return "It returned no stems.";

    const auto numChannels = mix.getNumChannels();
    if (numChannels <= 0 || mixStart < 0 || mixStart + count > mix.getNumSamples())
        return {}; // nothing to compare with: not the provider's fault

    bool finite = true;
    const auto mixPower = getMeanSquare(mix, mixStart, numChannels, count, finite);
    if (!finite)
        return {}; // the mix itself isn't sound: says nothing about the provider

    bool allSilent = true;
    for (const auto& stem : stems)
    {
        if (stem.getNumChannels() < 1 || stemStart < 0 || stemStart + count > stem.getNumSamples())
            return "Its output was the wrong size.";

        const auto power = getMeanSquare(stem, stemStart, std::min(numChannels, stem.getNumChannels()), count, finite);
        if (!finite)
            return "Its output wasn't a number.";
        if (power > maxEnergyRatio * mixPower + silentMeanSquare)
            return "Its output was much louder than the mix.";
        if (power > mixPower * silentMeanSquare)
            allSilent = false;
    }

    if (allSilent && mixPower > silentMeanSquare)
        return "Its output was silent.";
    return {};
}

//==============================================================================
/** The mix as the separator reads it, kept from the start until the first block has passed its
    check, so the next provider can read it again from the beginning (the caller's reader can't go
    back). After that it is let go as soon as it has been read past. */
class ProviderFallbackSeparator::Replay
{
public:
    explicit Replay(const MixReader& sourceToUse) : source(sourceToUse) {}

    juce::Result read(juce::AudioBuffer<float>& dest, int destStart, int numSamples)
    {
        int done = 0;
        if (cursor < heldCount)
        {
            done = std::min(numSamples, heldCount - cursor);
            for (int c = 0; c < dest.getNumChannels(); ++c)
            {
                if (c < held.getNumChannels())
                    dest.copyFrom(c, destStart, held, c, cursor, done);
                else
                    dest.clear(c, destStart, done);
            }
            cursor += done;
        }

        if (done < numSamples)
        {
            const auto rest = numSamples - done;
            if (const auto loaded = source(dest, destStart + done, rest); loaded.failed())
                return loaded;

            if (recording)
            {
                const auto channels = dest.getNumChannels();
                if (held.getNumChannels() != channels || held.getNumSamples() < heldCount + rest)
                    held.setSize(channels, std::max(heldCount + rest, 2 * held.getNumSamples()), true, false, true);
                for (int c = 0; c < channels; ++c)
                    held.copyFrom(c, heldCount, dest, c, destStart + done, rest);
                heldCount += rest;
            }
            cursor += rest;
        }

        if (!recording && heldCount > 0 && cursor >= heldCount)
        {
            held.setSize(0, 0);
            heldCount = 0;
        }
        return juce::Result::ok();
    }

    /** Reads from the start again. Only while recording. */
    void rewind() noexcept
    {
        jassert(recording);
        cursor = 0;
    }

    /** The first block passed: nothing more needs keeping. */
    void stopRecording() noexcept { recording = false; }

    /** The mix from sample 0, getHeldCount() samples of it (while recording). */
    const juce::AudioBuffer<float>& getHeld() const noexcept { return held; }
    int getHeldCount() const noexcept { return heldCount; }

private:
    const MixReader& source;
    juce::AudioBuffer<float> held;
    int heldCount = 0, cursor = 0;
    bool recording = true;

    JUCE_DECLARE_NON_COPYABLE(Replay)
};

//==============================================================================
ProviderFallbackSeparator::ProviderFallbackSeparator(std::vector<ExecutionProvider> orderToTry, Make makeOnProvider,
                                                     Hooks hooksToUse, juce::String id, double rate,
                                                     std::vector<Stem> stemsMade)
    : order(orderToTry.empty() ? std::vector<ExecutionProvider>{ExecutionProvider::cpu} : std::move(orderToTry)),
      make(std::move(makeOnProvider)),
      hooks(std::move(hooksToUse)),
      modelId(std::move(id)),
      sampleRate(rate),
      producedStems(std::move(stemsMade)),
      provider(order.front())
{
}

ProviderFallbackSeparator::~ProviderFallbackSeparator() = default;

bool ProviderFallbackSeparator::isRestartResult(const juce::Result& result)
{
    return result.failed() && result.getErrorMessage().startsWith(restartMarker);
}

juce::String ProviderFallbackSeparator::getUserMessage(const juce::Result& result)
{
    const auto message = result.getErrorMessage();
    return message.startsWith(restartMarker) ? message.substring(juce::String(restartMarker).length()) : message;
}

juce::String ProviderFallbackSeparator::getProviderDescription() const
{
    return settled != nullptr ? settled->getProviderDescription() : juce::String(getExecutionProviderName(provider));
}

void ProviderFallbackSeparator::phase(SeparationPhase phaseNow, ExecutionProvider on) const
{
    if (hooks.phaseChanged)
        hooks.phaseChanged(phaseNow, on);
}

void ProviderFallbackSeparator::fail(ExecutionProvider which, const juce::String& reason)
{
    failedProviders.push_back(which);
    if (hooks.failed)
        hooks.failed(which, reason);
}

std::optional<std::int64_t> ProviderFallbackSeparator::queryFootprint() const
{
    return hooks.footprint ? hooks.footprint() : std::nullopt;
}

juce::Result ProviderFallbackSeparator::separate(const juce::AudioBuffer<float>& mix,
                                                 std::vector<juce::AudioBuffer<float>>& stems,
                                                 const std::atomic<bool>* cancel, const Progress& progress)
{
    const int numSamples = mix.getNumSamples();
    stems.assign(producedStems.size(), juce::AudioBuffer<float>(mix.getNumChannels(), numSamples));

    int readPosition = 0, writePosition = 0;
    const MixReader readMix =
        [&mix, &readPosition, numSamples](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        const auto available = juce::jlimit(0, count, numSamples - readPosition);
        for (int c = 0; c < dest.getNumChannels(); ++c)
        {
            if (available > 0 && c < mix.getNumChannels())
                dest.copyFrom(c, destStart, mix, c, readPosition, available);
            else if (available > 0)
                dest.clear(c, destStart, available);
            if (available < count)
                dest.clear(c, destStart + available, count - available);
        }
        readPosition += available;
        return juce::Result::ok();
    };
    const StemWriter writeStems =
        [&stems, &writePosition, numSamples](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int count)
    {
        if (count > numSamples - writePosition || blocks.size() != stems.size())
            return juce::Result::fail("The separation produced the wrong amount of audio.");
        for (size_t s = 0; s < stems.size(); ++s)
            for (int c = 0; c < stems[s].getNumChannels() && c < blocks[s].getNumChannels(); ++c)
                stems[s].copyFrom(c, writePosition, blocks[s], c, start, count);
        writePosition += count;
        return juce::Result::ok();
    };

    const auto ran = separateStream(numSamples, readMix, writeStems, cancel, progress);
    if (ran.failed())
        stems.clear();
    return ran;
}

juce::Result ProviderFallbackSeparator::runSettled(int length, const MixReader& readMix, const StemWriter& writeStems,
                                                   const std::atomic<bool>* cancel, const Progress& progress)
{
    bool downstreamFailed = false;
    const MixReader read = [&readMix, &downstreamFailed](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        auto loaded = readMix(dest, destStart, count);
        if (loaded.failed())
            downstreamFailed = true;
        return loaded;
    };
    const StemWriter write =
        [&writeStems, &downstreamFailed](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int count)
    {
        auto written = writeStems(blocks, start, count);
        if (written.failed())
            downstreamFailed = true;
        return written;
    };

    phase(SeparationPhase::separating, provider);
    const auto ran = settled->separateStream(length, read, write, cancel, progress);
    if (ran.wasOk())
        return ran;
    if (cancel != nullptr && cancel->load())
        return core::Job::cancelledResult();
    if (downstreamFailed || isLowMemory(ran) || provider == ExecutionProvider::cpu)
        return ran;

    // A GPU that failed part-way: the output already went out, so the caller starts again without it.
    settled.reset();
    fail(provider, ran.getErrorMessage());
    return juce::Result::fail(juce::String(restartMarker) + getEngineName(provider) +
                              " failed part-way through: " + ran.getErrorMessage());
}

juce::Result ProviderFallbackSeparator::makeOn(ExecutionProvider candidate, std::unique_ptr<Separator>& made,
                                               std::function<juce::String()>& overBudget,
                                               const std::atomic<bool>* cancel)
{
    made.reset();
    const bool onGpu = candidate != ExecutionProvider::cpu;
    phase(SeparationPhase::preparing, candidate);

    const auto before = onGpu ? queryFootprint() : std::nullopt;
    const auto budget = onGpu && hooks.footprintBudget ? hooks.footprintBudget() : std::int64_t{0};
    overBudget = [this, before, budget]() -> juce::String
    {
        if (!before.has_value() || budget <= 0)
            return {};
        const auto now = queryFootprint();
        if (!now.has_value() || *now - *before <= budget)
            return {};
        return "It needed " + formatGigabytes(*now - *before) + " more memory (the limit here is " +
               formatGigabytes(budget) + ").";
    };

    auto created = make ? make(candidate, made) : juce::Result::fail("The separation model can't be loaded.");
    if (created.wasOk() && made == nullptr)
        created = juce::Result::fail("The " + modelId + " separation model couldn't be loaded.");
    if (created.failed())
    {
        made.reset();
        if (cancel != nullptr && cancel->load())
            return core::Job::cancelledResult();
        if (!onGpu || isLowMemory(created))
            return created;
        fail(candidate, created.getErrorMessage());
        return juce::Result::ok(); // the next provider
    }
    if (!juce::approximatelyEqual(made->getSampleRate(), sampleRate) || made->getStems() != producedStems)
    {
        made.reset();
        return juce::Result::fail("The " + modelId +
                                  " separation model doesn't have the sample rate or stems expected of it.");
    }
    if (onGpu && made->getProviderDescription() == "CPU")
    {
        made.reset();
        fail(candidate, "It couldn't run this model.");
        return juce::Result::ok();
    }
    if (const auto memory = overBudget(); memory.isNotEmpty())
    {
        made.reset();
        fail(candidate, memory);
        return juce::Result::ok();
    }
    return juce::Result::ok();
}

juce::Result ProviderFallbackSeparator::separateStream(int length, const MixReader& readMix,
                                                       const StemWriter& writeStems, const std::atomic<bool>* cancel,
                                                       const Progress& progress)
{
    if (length < 0 || !readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");
    if (settled != nullptr)
        return runSettled(length, readMix, writeStems, cancel, progress);

    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };
    Replay replay(readMix);

    for (const auto candidate : order)
    {
        if (std::find(failedProviders.begin(), failedProviders.end(), candidate) != failedProviders.end())
            continue;
        if (isCancelled())
            return core::Job::cancelledResult();

        provider = candidate;
        const bool onGpu = candidate != ExecutionProvider::cpu;

        // Crash protection: from here until the first block has passed, a crash marks this provider
        // bad. Anything that ends the attempt without a verdict says so (abandoned).
        bool trying = false;
        if (onGpu && hooks.trying)
        {
            hooks.trying(candidate);
            trying = true;
        }
        const auto abandon = [this, &trying, candidate]
        {
            if (trying && hooks.abandoned)
                hooks.abandoned(candidate);
            trying = false;
        };

        // 1. The session.
        std::unique_ptr<Separator> made;
        std::function<juce::String()> overBudget;
        if (const auto created = makeOn(candidate, made, overBudget, cancel); created.failed())
        {
            abandon();
            return created;
        }
        if (made == nullptr)
        {
            trying = false; // failed, and recorded as such
            continue;
        }

        // 2. The run, its first block checked before anything goes out.
        replay.rewind();
        bool passed = !onGpu;
        bool forwarded = false, downstreamFailed = false;
        juce::String badOutput;
        int position = 0;
        if (passed)
            replay.stopRecording(); // the CPU is the last resort: nothing to replay for
        phase(onGpu ? SeparationPhase::checking : SeparationPhase::separating, candidate);

        const MixReader read = [&replay, &downstreamFailed](juce::AudioBuffer<float>& dest, int destStart, int count)
        {
            auto loaded = replay.read(dest, destStart, count);
            if (loaded.failed())
                downstreamFailed = true;
            return loaded;
        };
        const StemWriter write = [&](const std::vector<juce::AudioBuffer<float>>& blocks, int start,
                                     int count) -> juce::Result
        {
            if (!passed && count > 0)
            {
                const auto checkable = juce::jlimit(0, count, replay.getHeldCount() - position);
                badOutput = OutputCheck::check(replay.getHeld(), position, blocks, start, checkable);
                if (badOutput.isEmpty())
                    badOutput = overBudget();
                if (badOutput.isNotEmpty())
                    return juce::Result::fail(badOutput);

                // 3. Settled: the rest streams straight through.
                passed = true;
                replay.stopRecording();
                trying = false;
                if (hooks.succeeded)
                    hooks.succeeded(candidate);
                phase(SeparationPhase::separating, candidate);
            }

            forwarded = true;
            auto written = writeStems(blocks, start, count);
            if (written.failed())
                downstreamFailed = true;
            position += count;
            return written;
        };

        const auto ran = made->separateStream(length, read, write, cancel, progress);
        if (ran.wasOk())
        {
            // Nothing was written (an empty mix) leaves no verdict: it ran, so it is kept for now.
            abandon();
            replay.stopRecording();
            settled = std::move(made);
            return ran;
        }

        if (isCancelled())
        {
            abandon();
            return core::Job::cancelledResult();
        }
        if (downstreamFailed || isLowMemory(ran) || !onGpu)
        {
            abandon();
            return ran;
        }

        made.reset();
        const auto reason = badOutput.isNotEmpty() ? badOutput : ran.getErrorMessage();
        trying = false;
        fail(candidate, reason);
        if (forwarded)
            return juce::Result::fail(juce::String(restartMarker) + getEngineName(candidate) +
                                      " failed part-way through: " + reason);
        // Nothing went out: the next provider reads the mix again from the start.
    }

    return juce::Result::fail("No engine could run the " + modelId + " separation model.");
}

juce::Result ProviderFallbackSeparator::separateFrom(int length, int firstSample, const MixRangeReader& readMix,
                                                     const StemRangeWriter& writeStems, const std::atomic<bool>* cancel,
                                                     const Progress& progress)
{
    if (length < 0 || !readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");

    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };

    // Settled: straight through, a failure part-way asking for a restart as in runSettled().
    if (settled != nullptr)
    {
        bool downstreamFailed = false;
        const MixRangeReader read =
            [&readMix, &downstreamFailed](juce::AudioBuffer<float>& dest, int destStart, int position, int count)
        {
            auto loaded = readMix(dest, destStart, position, count);
            if (loaded.failed())
                downstreamFailed = true;
            return loaded;
        };
        const StemRangeWriter write =
            [&writeStems, &downstreamFailed](const std::vector<juce::AudioBuffer<float>>& blocks, int start,
                                             int position, int count)
        {
            auto written = writeStems(blocks, start, position, count);
            if (written.failed())
                downstreamFailed = true;
            return written;
        };
        phase(SeparationPhase::separating, provider);
        const auto ran = settled->separateFrom(length, firstSample, read, write, cancel, progress);
        if (ran.wasOk())
            return ran;
        if (isCancelled())
            return core::Job::cancelledResult();
        if (downstreamFailed || isLowMemory(ran) || provider == ExecutionProvider::cpu)
            return ran;
        settled.reset();
        fail(provider, ran.getErrorMessage());
        return juce::Result::fail(juce::String(restartMarker) + getEngineName(provider) +
                                  " failed part-way through: " + ran.getErrorMessage());
    }

    juce::AudioBuffer<float> mixBlock;
    for (const auto candidate : order)
    {
        if (std::find(failedProviders.begin(), failedProviders.end(), candidate) != failedProviders.end())
            continue;
        if (isCancelled())
            return core::Job::cancelledResult();

        provider = candidate;
        const bool onGpu = candidate != ExecutionProvider::cpu;

        bool trying = false;
        if (onGpu && hooks.trying)
        {
            hooks.trying(candidate);
            trying = true;
        }
        const auto abandon = [this, &trying, candidate]
        {
            if (trying && hooks.abandoned)
                hooks.abandoned(candidate);
            trying = false;
        };

        std::unique_ptr<Separator> made;
        std::function<juce::String()> overBudget;
        if (const auto created = makeOn(candidate, made, overBudget, cancel); created.failed())
        {
            abandon();
            return created;
        }
        if (made == nullptr)
        {
            trying = false;
            continue;
        }

        bool passed = !onGpu;
        bool forwarded = false, downstreamFailed = false;
        juce::String badOutput;
        phase(onGpu ? SeparationPhase::checking : SeparationPhase::separating, candidate);

        const MixRangeReader read =
            [&readMix, &downstreamFailed](juce::AudioBuffer<float>& dest, int destStart, int position, int count)
        {
            auto loaded = readMix(dest, destStart, position, count);
            if (loaded.failed())
                downstreamFailed = true;
            return loaded;
        };
        const StemRangeWriter write = [&](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int position,
                                          int count) -> juce::Result
        {
            if (!passed && count > 0)
            {
                // The same samples of the mix, read again to compare with.
                if (mixBlock.getNumChannels() != 2 || mixBlock.getNumSamples() < count)
                    mixBlock.setSize(2, count, false, false, true);
                if (const auto loaded = readMix(mixBlock, 0, position, count); loaded.failed())
                {
                    downstreamFailed = true;
                    return loaded;
                }
                badOutput = OutputCheck::check(mixBlock, 0, blocks, start, count);
                if (badOutput.isEmpty())
                    badOutput = overBudget();
                if (badOutput.isNotEmpty())
                    return juce::Result::fail(badOutput);

                passed = true;
                trying = false;
                if (hooks.succeeded)
                    hooks.succeeded(candidate);
                phase(SeparationPhase::separating, candidate);
            }

            forwarded = true;
            auto written = writeStems(blocks, start, position, count);
            if (written.failed())
                downstreamFailed = true;
            return written;
        };

        const auto ran = made->separateFrom(length, firstSample, read, write, cancel, progress);
        if (ran.wasOk())
        {
            abandon();
            settled = std::move(made);
            return ran;
        }
        if (isCancelled())
        {
            abandon();
            return core::Job::cancelledResult();
        }
        if (downstreamFailed || isLowMemory(ran) || !onGpu)
        {
            abandon();
            return ran;
        }

        made.reset();
        const auto reason = badOutput.isNotEmpty() ? badOutput : ran.getErrorMessage();
        trying = false;
        fail(candidate, reason);
        if (forwarded)
            return juce::Result::fail(juce::String(restartMarker) + getEngineName(candidate) +
                                      " failed part-way through: " + reason);
        // Nothing went out: the next provider starts again; the mix can be read anywhere.
    }

    return juce::Result::fail("No engine could run the " + modelId + " separation model.");
}

} // namespace gedit::ai
