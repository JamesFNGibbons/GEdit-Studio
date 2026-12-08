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

#include "OfflineRenderer.h"

#include "Core/Jobs/Job.h"
#include "Engine/DeviceChain.h"

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace gedit::engine
{

namespace
{
/** Seconds of timeline the settings cover (range plus tail). */
double renderSeconds(const ArrangementSnapshot& snapshot, const OfflineRenderer::Settings& settings) noexcept
{
    return juce::jmax(0.0, settings.range.length()) * snapshot.secondsPerBeat + juce::jmax(0.0, settings.tailSeconds);
}

// Progress is reported about this often (in blocks), so the callback stays cheap.
constexpr int progressInterval = 64;

/** The master bus of an offline render: just the master devices. */
struct ChainMaster final : MasterProcessor
{
    explicit ChainMaster(DeviceChain* c) : chain(c) {}
    void processMaster(juce::AudioBuffer<float>& mix, int numSamples) noexcept override
    {
        if (chain != nullptr)
            chain->process(mix, 0, numSamples);
    }
    DeviceChain* chain;
};
} // namespace

juce::int64 OfflineRenderer::getLengthInSamples(const ArrangementSnapshot& snapshot, const Settings& settings) noexcept
{
    if (settings.sampleRate <= 0.0)
        return 0;
    // Tolerance so a range that is a whole number of samples long doesn't gain one from rounding.
    return static_cast<juce::int64>(std::ceil(renderSeconds(snapshot, settings) * settings.sampleRate - 1.0e-6));
}

juce::Result OfflineRenderer::render(const ArrangementSnapshot& snapshot, SourceAudioList sources,
                                     const Settings& settings, juce::AudioBuffer<float>& out,
                                     const std::atomic<bool>* cancel, const ProgressCallback& progress)
{
    out.setSize(2, 0);

    if (settings.sampleRate <= 0.0 || snapshot.secondsPerBeat <= 0.0 || settings.blockSize <= 0)
        return juce::Result::fail("Can't render: the sample rate or tempo is invalid.");
    if (settings.range.isEmpty() && settings.tailSeconds <= 0.0)
        return juce::Result::fail("There is nothing to render: the range is empty.");
    if (renderSeconds(snapshot, settings) > maxLengthSeconds)
        return juce::Result::fail("The range is too long to render (the limit is " +
                                  juce::String(juce::roundToInt(maxLengthSeconds / 3600.0)) + " hours).");

    const auto length = getLengthInSamples(snapshot, settings);
    if (length <= 0 || length > std::numeric_limits<int>::max())
        return juce::Result::fail("There is nothing to render: the range is empty.");

    // Export plays straight through its range: the loop brace only applies to playback.
    auto straight = snapshot;
    straight.loop.enabled = false;

    const auto numSamples = static_cast<int>(length);
    out.setSize(2, numSamples, false, true, false);
    out.clear();

    // A fresh scratch, as the audio callback has when playback starts: every track begins at its
    // target gain, so the result doesn't depend on what was rendered before.
    RenderScratch scratch;
    scratch.prepare(settings.blockSize, static_cast<int>(snapshot.tracks.size()),
                    StretchSettings::forOfflineRender(snapshot, settings.sampleRate));

    // Fresh devices too, built from the snapshot's settings exactly as the engine builds them.
    std::vector<std::unique_ptr<DeviceChain>> chainOwners;
    std::vector<DeviceChain*> trackChains(snapshot.tracks.size(), nullptr);
    if (settings.trackDevices)
    {
        for (size_t i = 0; i < snapshot.tracks.size(); ++i)
        {
            if (snapshot.tracks[i].devices.isEmpty())
                continue;
            chainOwners.push_back(
                std::make_unique<DeviceChain>(snapshot.tracks[i].devices, settings.sampleRate, settings.blockSize));
            trackChains[i] = chainOwners.back().get();
        }
    }
    std::unique_ptr<DeviceChain> masterChain;
    if (settings.masterDevices && !snapshot.masterChainBypassed && !snapshot.masterDevices.isEmpty())
        masterChain = std::make_unique<DeviceChain>(snapshot.masterDevices, settings.sampleRate, settings.blockSize);
    ChainMaster master{masterChain.get()};
    const auto latency = masterChain != nullptr ? juce::jmax(0, masterChain->getLatencySamples()) : 0;

    ArrangementRenderer::Options options{settings.sampleRate, settings.metronome};
    options.trackChains = trackChains;
    options.master = masterChain != nullptr ? &master : nullptr;

    // Rendered a block at a time into `block`, then copied into place: with master devices the output
    // is shifted back by their latency, and the last `latency` samples come from flushing them.
    juce::AudioBuffer<float> block(2, settings.blockSize);
    auto position = settings.range.start;
    int blocks = 0;
    const auto total = numSamples + latency;

    for (int done = 0; done < total;)
    {
        if (cancel != nullptr && cancel->load())
        {
            out.setSize(2, 0);
            return core::Job::cancelledResult();
        }

        block.clear();
        auto n = juce::jmin(settings.blockSize, total - done);
        if (done < numSamples)
        {
            // Carry the playhead from block to block exactly as AudioEngine's callback does.
            n = juce::jmin(n, numSamples - done);
            position = ArrangementRenderer::render(straight, sources, scratch, block, 0, n, position, options);
        }
        else
        {
            // Past the end: silence through the master devices, to flush what their latency holds back.
            master.processMaster(block, n);
        }

        // Render sample i belongs at i - latency.
        auto destination = done - latency;
        auto offset = 0;
        auto count = n;
        if (destination < 0)
        {
            offset = -destination;
            count -= offset;
            destination = 0;
        }
        for (int ch = 0; ch < 2 && count > 0; ++ch)
            out.copyFrom(ch, destination, block, ch, offset, count);
        done += n;

        if (progress && (++blocks % progressInterval == 0 || done == total))
            progress(static_cast<double>(done) / static_cast<double>(total));
    }

    return juce::Result::ok();
}

model::BeatRange OfflineRenderer::getArrangementRange(const ArrangementSnapshot& snapshot) noexcept
{
    const auto endSeconds = snapshot.getEndSeconds();

    if (endSeconds <= 0.0 || snapshot.secondsPerBeat <= 0.0)
        return {};
    return {0.0, endSeconds / snapshot.secondsPerBeat};
}

std::optional<model::BeatRange> OfflineRenderer::getLoopRange(const ArrangementSnapshot& snapshot) noexcept
{
    if (snapshot.loop.range.isEmpty())
        return std::nullopt;
    return snapshot.loop.range;
}

float OfflineRenderer::getPeak(const juce::AudioBuffer<float>& buffer) noexcept
{
    return buffer.getNumSamples() > 0 ? buffer.getMagnitude(0, buffer.getNumSamples()) : 0.0f;
}

juce::int64 OfflineRenderer::countClippedSamples(const juce::AudioBuffer<float>& buffer) noexcept
{
    juce::int64 count = 0;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const auto* data = buffer.getReadPointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            count += std::abs(data[i]) > 1.0f ? 1 : 0;
    }
    return count;
}

float OfflineRenderer::normaliseToPeak(juce::AudioBuffer<float>& buffer, float ceilingDb) noexcept
{
    const auto peak = getPeak(buffer);
    if (peak <= 0.0f)
        return 1.0f;

    const auto gain = juce::Decibels::decibelsToGain(ceilingDb) / peak;
    buffer.applyGain(gain);
    return gain;
}

} // namespace gedit::engine
