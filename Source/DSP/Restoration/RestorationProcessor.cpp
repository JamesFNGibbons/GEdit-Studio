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

#include "DSP/Restoration/Restoration.h"

#include "DSP/Restoration/Declicker.h"
#include "DSP/Restoration/Declipper.h"
#include "DSP/Restoration/Decrackler.h"
#include "DSP/Restoration/Dehisser.h"
#include "DSP/Restoration/Dehummer.h"
#include "DSP/Restoration/RestorationMath.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace gedit::dsp
{

namespace
{

using OutputCallback = std::function<juce::Result(juce::AudioBuffer<float>& wet, juce::AudioBuffer<float>& dry,
                                                  int offset, juce::int64 fileStart, int count)>;

/** Delays every channel by a fixed number of samples (the dry path of the difference output). */
class SampleDelay
{
public:
    SampleDelay(int numChannelsToUse, int delayToUse) : delay(std::max(0, delayToUse))
    {
        buffer.setSize(std::max(1, numChannelsToUse), std::max(1, delay));
        buffer.clear();
    }

    void process(float* const* channels, int numChannels, int numSamples)
    {
        if (delay == 0)
            return;
        auto* const* ring = buffer.getArrayOfWritePointers();
        for (int i = 0; i < numSamples; ++i)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto delayed = ring[ch][position];
                ring[ch][position] = channels[ch][i];
                channels[ch][i] = delayed;
            }
            position = (position + 1) % delay;
        }
    }

private:
    const int delay;
    int position = 0;
    juce::AudioBuffer<float> buffer;
};

/** Streams [0, total + latency) of input through `stages` in calls of `ioBlock` samples (silence
    past the end flushes them) and hands every output sample for [0, total) to `onOutput`, in order. */
juce::Result streamThrough(const std::vector<RestorationStage*>& stages, int numChannels, int ioBlock,
                           const RestorationProcessor::ReadFunction& read, juce::int64 total, SampleDelay* dryDelay,
                           const OutputCallback& onOutput, const std::function<bool(float)>& keepGoing,
                           float progressStart, float progressSpan)
{
    juce::int64 latency = 0;
    for (auto* stage : stages)
        latency += stage->getLatencySamples();

    juce::AudioBuffer<float> block(numChannels, ioBlock), dry(numChannels, dryDelay != nullptr ? ioBlock : 1);
    block.clear();
    dry.clear();
    const auto end = total + latency;

    for (juce::int64 position = 0; position < end;)
    {
        const auto count = static_cast<int>(std::min<juce::int64>(ioBlock, end - position));
        const auto real = static_cast<int>(std::clamp<juce::int64>(total - position, 0, count));
        if (real > 0)
        {
            const auto result = read(block, position, real);
            if (result.failed())
                return result;
        }

        auto* const* data = block.getArrayOfWritePointers();
        for (int ch = 0; ch < numChannels; ++ch)
            if (count > real)
                juce::FloatVectorOperations::clear(data[ch] + real, count - real);

        if (dryDelay != nullptr)
        {
            auto* const* dryData = dry.getArrayOfWritePointers();
            for (int ch = 0; ch < numChannels; ++ch)
                juce::FloatVectorOperations::copy(dryData[ch], data[ch], count);
            dryDelay->process(dryData, numChannels, count);
        }

        for (auto* stage : stages)
            stage->process(data, count);

        const auto outStart = position - latency;
        const auto offset = static_cast<int>(std::clamp<juce::int64>(-outStart, 0, count));
        if (offset < count)
        {
            const auto result = onOutput(block, dry, offset, outStart + offset, count - offset);
            if (result.failed())
                return result;
        }

        position += count;
        const auto fraction = static_cast<double>(position) / static_cast<double>(end);
        if (keepGoing && !keepGoing(progressStart + progressSpan * static_cast<float>(fraction)))
            return juce::Result::fail("Cancelled");
    }
    return juce::Result::ok();
}

} // namespace

RestorationProcessor::RestorationProcessor(RestorationSettings settingsToUse, double sampleRateToUse,
                                           int numChannelsToUse)
    : settings(std::move(settingsToUse)),
      sampleRate(sampleRateToUse),
      numChannels(numChannelsToUse)
{
}

RestorationProcessor::~RestorationProcessor() = default;

int RestorationProcessor::getLatencySamples() const noexcept
{
    return 0; // process() compensates the modules' latency internally
}

void RestorationProcessor::setOutputDifference(bool shouldOutputDifference)
{
    outputDifference = shouldOutputDifference;
}

void RestorationProcessor::setBlockSize(int samples) { blockSize = std::max(16, samples); }

void RestorationProcessor::setNoiseProfile(const juce::AudioBuffer<float>& noiseOnly)
{
    const auto keep = std::min(noiseOnly.getNumSamples(), restoration::samplesFor(10.0, sampleRate));
    noiseProfile.setSize(noiseOnly.getNumChannels(), keep);
    for (int ch = 0; ch < noiseOnly.getNumChannels(); ++ch)
        noiseProfile.copyFrom(ch, 0, noiseOnly, ch, 0, keep);
}

juce::Result RestorationProcessor::process(const ReadFunction& read, const WriteFunction& write,
                                           juce::int64 totalSamples,
                                           const std::function<bool(float progress)>& keepGoing)
{
    stats = {};
    if (numChannels < 1 || !(sampleRate > 0.0))
        return juce::Result::fail("Restoration needs at least one channel and a valid sample rate.");
    if (totalSamples <= 0)
        return juce::Result::ok();

    const int ioBlock = blockSize;
    auto gain = restoration::decibelsToGain(static_cast<double>(settings.outputTrimDb));
    float progressStart = 0.0f;

    // De-clip headroom: find the clip levels, then measure how far the declipped peaks reach, so the
    // whole output can be lowered uniformly (once, before anything is written) to fit them.
    ClipLevels levels;
    const bool declip = settings.declip.enabled;
    if (declip)
    {
        ClipLevelScanner scanner(numChannels);
        juce::AudioBuffer<float> buffer(numChannels, ioBlock);
        for (juce::int64 position = 0; position < totalSamples; position += ioBlock)
        {
            const auto count = static_cast<int>(std::min<juce::int64>(ioBlock, totalSamples - position));
            const auto result = read(buffer, position, count);
            if (result.failed())
                return result;
            scanner.addBlock(buffer.getArrayOfReadPointers(), count);
            const auto fraction = static_cast<double>(position + count) / static_cast<double>(totalSamples);
            if (keepGoing && !keepGoing(0.05f * static_cast<float>(fraction)))
                return juce::Result::fail("Cancelled");
        }
        levels = scanner.getLevels();
        progressStart = 0.05f;

        if (Declipper::mayBeClipped(levels))
        {
            Declipper measure(settings.declip.strength, levels, sampleRate, numChannels);
            double peak = 0.0;
            const auto result = streamThrough(
                {&measure}, numChannels, ioBlock, read, totalSamples, nullptr,
                [&peak](juce::AudioBuffer<float>& wet, juce::AudioBuffer<float>&, int offset, juce::int64, int count)
                {
                    for (int ch = 0; ch < wet.getNumChannels(); ++ch)
                    {
                        const auto range =
                            juce::FloatVectorOperations::findMinAndMax(wet.getReadPointer(ch, offset), count);
                        peak = std::max({peak, std::abs(static_cast<double>(range.getStart())),
                                         std::abs(static_cast<double>(range.getEnd()))});
                    }
                    return juce::Result::ok();
                },
                keepGoing, 0.05f, 0.10f);
            if (result.failed())
                return result;

            const auto ceiling = restoration::decibelsToGain(-0.2);
            if (peak * gain > ceiling)
            {
                const auto headroom = ceiling / (peak * gain);
                gain *= headroom;
                stats.headroomDb = static_cast<float>(20.0 * std::log10(headroom));
            }
            progressStart = 0.15f;
        }
    }

    // The chain, in order: declip, declick, decrackle, dehum, dehiss.
    std::vector<std::unique_ptr<RestorationStage>> owned;
    Declipper* declipper = nullptr;
    Declicker* declicker = nullptr;
    Decrackler* decrackler = nullptr;
    Dehummer* dehummer = nullptr;
    juce::int64 latencyBeforeDeclick = 0;
    const auto preserve = settings.preserveTransients;

    if (declip && Declipper::mayBeClipped(levels))
    {
        auto stage = std::make_unique<Declipper>(settings.declip.strength, levels, sampleRate, numChannels);
        declipper = stage.get();
        latencyBeforeDeclick += stage->getLatencySamples();
        owned.push_back(std::move(stage));
    }
    if (settings.declick.enabled)
    {
        auto stage = std::make_unique<Declicker>(settings.declick.strength, preserve, sampleRate, numChannels);
        declicker = stage.get();
        owned.push_back(std::move(stage));
    }
    if (settings.decrackle.enabled)
    {
        auto stage = std::make_unique<Decrackler>(settings.decrackle.strength, preserve, sampleRate, numChannels);
        decrackler = stage.get();
        owned.push_back(std::move(stage));
    }
    if (settings.dehum.enabled)
    {
        auto stage =
            std::make_unique<Dehummer>(settings.dehum.strength, settings.humFrequency, sampleRate, numChannels);
        dehummer = stage.get();
        owned.push_back(std::move(stage));
    }
    if (settings.dehiss.enabled)
    {
        auto stage = std::make_unique<Dehisser>(settings.dehiss.strength, preserve, sampleRate, numChannels);
        if (noiseProfile.getNumSamples() > 0)
            stage->setNoiseProfile(noiseProfile);
        owned.push_back(std::move(stage));
    }

    std::vector<RestorationStage*> stages;
    int latency = 0;
    for (auto& stage : owned)
    {
        stages.push_back(stage.get());
        latency += stage->getLatencySamples();
    }

    std::unique_ptr<SampleDelay> dryDelay;
    if (outputDifference)
        dryDelay = std::make_unique<SampleDelay>(numChannels, latency);

    const auto outputGain = static_cast<float>(gain);
    const bool unity = std::abs(gain - 1.0) < 1.0e-9;
    const bool difference = outputDifference;
    const int channels = numChannels;

    const auto result = streamThrough(
        stages, numChannels, ioBlock, read, totalSamples, dryDelay.get(),
        [&](juce::AudioBuffer<float>& wet, juce::AudioBuffer<float>& dry, int offset, juce::int64 fileStart, int count)
        {
            auto* const* wetData = wet.getArrayOfWritePointers();
            for (int ch = 0; ch < channels; ++ch)
            {
                auto* w = wetData[ch] + offset;
                if (difference)
                {
                    const auto* d = dry.getReadPointer(ch, offset);
                    for (int i = 0; i < count; ++i)
                        w[i] = d[i] - w[i];
                }
                if (!unity)
                    juce::FloatVectorOperations::multiply(w, outputGain, count);
            }
            const juce::AudioBuffer<float> view(wetData, channels, offset, count);
            return write(view, fileStart, count);
        },
        keepGoing, progressStart, 1.0f - progressStart);

    if (declipper != nullptr)
        stats.clippedRunsRepaired = declipper->getNumRunsRepaired();
    if (declicker != nullptr)
    {
        stats.clicksRepaired = declicker->getNumRepaired();
        stats.clickFallbacks = declicker->getNumFallbacks();
        for (const auto& region : declicker->getRepairedRegions())
        {
            const auto start = region.first - latencyBeforeDeclick;
            const auto end = region.second - latencyBeforeDeclick;
            if (end > 0 && start < totalSamples)
                stats.clickRegions.emplace_back(std::max<juce::int64>(0, start), std::min(totalSamples, end));
        }
    }
    if (decrackler != nullptr)
    {
        stats.cracklesRepaired = decrackler->getNumRepaired();
        stats.crackleSamplesLimited = decrackler->getNumLimited();
    }
    if (dehummer != nullptr)
        stats.humFrequency = static_cast<float>(dehummer->getTrackedFrequency());

    return result;
}

juce::Result RestorationProcessor::processRegion(juce::AudioBuffer<float>& audio)
{
    if (audio.getNumChannels() != numChannels)
        return juce::Result::fail("The preview region has a different channel count from the processor.");

    // Output positions always trail the read positions by the chain's latency, so the region can be
    // overwritten in place as it streams.
    const auto read = [&audio](juce::AudioBuffer<float>& destination, juce::int64 start, int count)
    {
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            juce::FloatVectorOperations::copy(destination.getWritePointer(ch),
                                              audio.getReadPointer(ch, static_cast<int>(start)), count);
        return juce::Result::ok();
    };
    const auto write = [&audio](const juce::AudioBuffer<float>& source, juce::int64 start, int count)
    {
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            juce::FloatVectorOperations::copy(audio.getWritePointer(ch, static_cast<int>(start)),
                                              source.getReadPointer(ch), count);
        return juce::Result::ok();
    };
    return process(read, write, audio.getNumSamples(), [](float) { return true; });
}

} // namespace gedit::dsp
