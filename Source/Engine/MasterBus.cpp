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

#include "Engine/MasterBus.h"

#include "Engine/DeviceChain.h"

#include <cmath>
#include <limits>

namespace gedit::engine
{

namespace
{
constexpr double abRampSeconds = 0.03;    // the A/B crossfade
constexpr double matchRampSeconds = 0.25; // level-match gain changes
constexpr float maxLevelMatchDb = 24.0f;

bool usable(float lufs) noexcept { return std::isfinite(lufs) && lufs > MasterBus::silentLufs; }
} // namespace

MasterBus::MasterBus()
{
    dsp::LoudnessMeter::Reading silent{};
    silent.momentaryLufs = silent.shortTermLufs = silent.integratedLufs = -std::numeric_limits<float>::infinity();
    silent.truePeakDb = silent.samplePeakDb = -std::numeric_limits<float>::infinity();
    silent.loudnessRange = 0.0f;
    store(masteredReading, silent);
    store(originalReading, silent);
}

void MasterBus::prepare(double sampleRate, int maxBlockSize)
{
    const auto block = juce::jmax(1, maxBlockSize);
    dry.setSize(2, block, false, true, false);
    originalMeter.prepare(sampleRate, block, 2);
    masteredMeter.prepare(sampleRate, block, 2);
    originalMix.reset(sampleRate, abRampSeconds);
    originalMix.setCurrentAndTargetValue(originalWanted ? 1.0f : 0.0f);
    matchGain.reset(sampleRate, matchRampSeconds);
    matchGain.setCurrentAndTargetValue(1.0f);
    minAutoResetSamples = static_cast<juce::int64>(std::ceil(minAutoResetSeconds * sampleRate));
    samplesSinceReset = minAutoResetSamples; // the first automatic reset is honoured at once
    preparedSampleRate.store(sampleRate);
    preTap.clear();
    postTap.clear();
}

float MasterBus::computeLevelMatchDb(const dsp::LoudnessMeter::Reading& mastered,
                                     const dsp::LoudnessMeter::Reading& original) noexcept
{
    float db = 0.0f;
    if (usable(mastered.integratedLufs) && usable(original.integratedLufs))
        db = mastered.integratedLufs - original.integratedLufs;
    else if (usable(mastered.shortTermLufs) && usable(original.shortTermLufs))
        db = mastered.shortTermLufs - original.shortTermLufs;
    return juce::jlimit(-maxLevelMatchDb, maxLevelMatchDb, db);
}

void MasterBus::processMaster(juce::AudioBuffer<float>& mix, int numSamples) noexcept
{
    if (numSamples <= 0 || mix.getNumChannels() < 2)
        return;
    if (numSamples > dry.getNumSamples())
    {
        jassertfalse; // prepare() was given a smaller block size
        return;
    }

    // A manual reset happens at once; an automatic one at most once per minAutoResetSeconds of audio
    // (a held request is honoured when the window ends).
    bool reset = resetRequested.exchange(false);
    if (!reset && samplesSinceReset >= minAutoResetSamples && autoResetRequested.load())
        reset = true;
    if (reset)
    {
        autoResetRequested.store(false);
        originalMeter.reset();
        masteredMeter.reset();
        samplesSinceReset = 0;
        resetCount.fetch_add(1);
    }
    samplesSinceReset += numSamples;

    // The original: measured, and kept for the A/B switch.
    originalMeter.process(mix, numSamples);
    tapSamples(preTap, mix, numSamples);
    for (int ch = 0; ch < 2; ++ch)
        dry.copyFrom(ch, 0, mix, ch, 0, numSamples);

    // The mastered mix.
    if (currentChain != nullptr)
        currentChain->process(mix, 0, numSamples);
    masteredMeter.process(mix, numSamples);
    tapSamples(postTap, mix, numSamples);
    storeDeviceGainReduction();

    const auto mastered = masteredMeter.getReading();
    const auto original = originalMeter.getReading();
    store(masteredReading, mastered);
    store(originalReading, original);
    gainReduction.store(currentChain != nullptr ? currentChain->getGainReductionDb() : 0.0f);

    const auto matchDb = levelMatch.load() ? computeLevelMatchDb(mastered, original) : 0.0f;
    levelMatchDb.store(matchDb);
    matchGain.setTargetValue(juce::Decibels::decibelsToGain(matchDb));
    originalMix.setTargetValue(originalWanted ? 1.0f : 0.0f);

    // A/B: mastered, original (level-matched) or a crossfade between them while switching.
    if (!originalMix.isSmoothing() && originalMix.getCurrentValue() <= 0.0f)
    {
        matchGain.skip(numSamples);
        return;
    }

    auto* left = mix.getWritePointer(0);
    auto* right = mix.getWritePointer(1);
    const auto* dryLeft = dry.getReadPointer(0);
    const auto* dryRight = dry.getReadPointer(1);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto x = originalMix.getNextValue();
        const auto g = matchGain.getNextValue() * x;
        const auto wet = 1.0f - x;
        left[i] = left[i] * wet + dryLeft[i] * g;
        right[i] = right[i] * wet + dryRight[i] * g;
    }
}

void MasterBus::tapSamples(core::SampleRing& ring, const juce::AudioBuffer<float>& buffer, int numSamples) noexcept
{
    if (tapEnabled.load(std::memory_order_relaxed))
        ring.pushMixed(buffer.getReadPointer(0), buffer.getReadPointer(1), numSamples);
}

void MasterBus::storeDeviceGainReduction() noexcept
{
    for (int i = 0; i < maxMeteredDevices; ++i)
        deviceGainReduction[static_cast<size_t>(i)].store(
            currentChain != nullptr ? currentChain->getGainReductionDb(i) : 0.0f, std::memory_order_relaxed);
}

bool MasterBus::readSpectrumTap(TapPoint point, float* destination, int numSamples) const noexcept
{
    return (point == TapPoint::preChain ? preTap : postTap).readLatest(destination, numSamples);
}

float MasterBus::getDeviceGainReductionDb(int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= maxMeteredDevices)
        return 0.0f;
    return deviceGainReduction[static_cast<size_t>(slotIndex)].load(std::memory_order_relaxed);
}

MasterMeters MasterBus::getMeters() const noexcept
{
    MasterMeters meters;
    meters.mastered = load(masteredReading);
    meters.original = load(originalReading);
    meters.gainReductionDb = gainReduction.load();
    meters.levelMatchDb = levelMatchDb.load();
    return meters;
}

void MasterBus::store(AtomicReading& target, const dsp::LoudnessMeter::Reading& r) noexcept
{
    target[0].store(r.momentaryLufs, std::memory_order_relaxed);
    target[1].store(r.shortTermLufs, std::memory_order_relaxed);
    target[2].store(r.integratedLufs, std::memory_order_relaxed);
    target[3].store(r.loudnessRange, std::memory_order_relaxed);
    target[4].store(r.truePeakDb, std::memory_order_relaxed);
    target[5].store(r.samplePeakDb, std::memory_order_relaxed);
}

dsp::LoudnessMeter::Reading MasterBus::load(const AtomicReading& source) noexcept
{
    dsp::LoudnessMeter::Reading r{};
    r.momentaryLufs = source[0].load(std::memory_order_relaxed);
    r.shortTermLufs = source[1].load(std::memory_order_relaxed);
    r.integratedLufs = source[2].load(std::memory_order_relaxed);
    r.loudnessRange = source[3].load(std::memory_order_relaxed);
    r.truePeakDb = source[4].load(std::memory_order_relaxed);
    r.samplePeakDb = source[5].load(std::memory_order_relaxed);
    return r;
}

} // namespace gedit::engine
