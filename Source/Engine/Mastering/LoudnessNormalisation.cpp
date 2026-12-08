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

#include "Engine/Mastering/LoudnessNormalisation.h"

#include "DSP/Mastering/LoudnessMeter.h"
#include "Engine/DeviceChain.h"
#include "Engine/Mastering/MasteringDevices.h"

#include <cmath>

namespace gedit::engine
{

namespace
{
constexpr int measureBlock = 4096;
constexpr float silentLufs = -70.0f;

float finiteOr(float value, float fallback) noexcept { return std::isfinite(value) ? value : fallback; }
} // namespace

LoudnessNormalisation::Plan LoudnessNormalisation::plan(float measuredLufs, float measuredTruePeakDb, float targetLufs,
                                                        float ceilingDb) noexcept
{
    Plan p;
    const auto peak = finiteOr(measuredTruePeakDb, -100.0f);
    if (!(measuredLufs > silentLufs) || !std::isfinite(measuredLufs))
    {
        p.expectedTruePeakDb = peak;
        return p; // silence: nothing to normalise
    }

    p.gainDb = juce::jlimit(-maxGainDb, maxGainDb, targetLufs - measuredLufs);
    p.expectedTruePeakDb = peak + p.gainDb;
    p.needsLimiter = p.expectedTruePeakDb > ceilingDb + ceilingTolerance;
    return p;
}

float LoudnessNormalisation::safetyTrimDb(float truePeakDb, float ceilingDb) noexcept
{
    if (!std::isfinite(truePeakDb))
        return 0.0f;
    return juce::jmin(0.0f, ceilingDb - truePeakDb);
}

LoudnessMeasurement LoudnessNormalisation::measure(const juce::AudioBuffer<float>& buffer, double sampleRate,
                                                   const std::atomic<bool>* cancel)
{
    LoudnessMeasurement result;
    const auto length = buffer.getNumSamples();
    if (length <= 0 || sampleRate <= 0.0 || buffer.getNumChannels() == 0)
        return result;

    dsp::LoudnessMeter meter;
    meter.prepare(sampleRate, measureBlock, 2);
    juce::AudioBuffer<float> block(2, measureBlock);
    for (int done = 0; done < length; done += measureBlock)
    {
        if (cancel != nullptr && cancel->load())
            return result;
        const auto n = juce::jmin(measureBlock, length - done);
        for (int ch = 0; ch < 2; ++ch)
            block.copyFrom(ch, 0, buffer, juce::jmin(ch, buffer.getNumChannels() - 1), done, n);
        meter.process(block, n);
    }

    const auto reading = meter.getReading();
    result.integratedLufs = finiteOr(reading.integratedLufs, -100.0f);
    result.truePeakDb = finiteOr(reading.truePeakDb, -100.0f);
    result.loudnessRange = finiteOr(reading.loudnessRange, 0.0f);
    return result;
}

bool LoudnessNormalisation::limit(juce::AudioBuffer<float>& buffer, double sampleRate, float ceilingDb,
                                  const dsp::EffectRegistry& registry)
{
    auto slot = mastering::makeSlot(
        mastering::limiterId,
        [ceilingDb](dsp::Effect& limiter)
        {
            mastering::set(limiter, mastering::Role::limiterCeiling, ceilingDb);
            mastering::set(limiter, mastering::Role::limiterGain, 0.0f);
        },
        registry);
    if (!slot)
        return false;

    model::EffectChainState chain;
    chain.slots.push_back(std::move(*slot));
    DeviceChain limiter(chain, sampleRate, 512, registry);
    limiter.processOffline(buffer);
    return true;
}

} // namespace gedit::engine
