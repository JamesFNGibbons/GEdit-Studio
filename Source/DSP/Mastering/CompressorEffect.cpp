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

#include "DSP/Mastering/CompressorEffect.h"

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/MasteringParameters.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr float sideChainOffBelowHz = 20.0f;
constexpr double rmsWindowMs = 10.0;
constexpr double autoReleaseAverageMs = 1000.0;
constexpr double autoReleaseFastMs = 40.0;
constexpr double autoReleaseSlowMs = 1000.0;
} // namespace

CompressorEffect::CompressorEffect()
    : threshold(parameters().add("threshold", "Threshold", juce::NormalisableRange<float>(-60.0f, 0.0f), -18.0f,
                                 mastering::decibelOptions())),
      ratio(parameters().add("ratio", "Ratio", mastering::skewedRange(1.0f, 20.0f, 4.0f), 4.0f,
                             mastering::ratioOptions())),
      knee(parameters().add("knee", "Knee", juce::NormalisableRange<float>(0.0f, 24.0f), 6.0f,
                            mastering::decibelOptions())),
      attack(parameters().add("attack", "Attack", mastering::skewedRange(0.05f, 250.0f, 10.0f), 10.0f,
                              mastering::millisecondOptions())),
      release(parameters().add("release", "Release", mastering::skewedRange(5.0f, 2500.0f, 150.0f), 150.0f,
                               mastering::millisecondOptions())),
      autoRelease(parameters().add("auto_release", "Auto Release", mastering::choiceRange(2), 0.0f,
                                   mastering::switchOptions())),
      makeup(parameters().add("makeup", "Makeup", juce::NormalisableRange<float>(-12.0f, 24.0f), 0.0f,
                              mastering::decibelOptions())),
      autoMakeup(
          parameters().add("auto_makeup", "Auto Makeup", mastering::choiceRange(2), 0.0f, mastering::switchOptions())),
      mix(parameters().add("mix", "Mix", juce::NormalisableRange<float>(0.0f, 100.0f), 100.0f,
                           mastering::percentOptions())),
      lookahead(parameters().add("lookahead", "Lookahead", juce::NormalisableRange<float>(0.0f, maximumLookaheadMs),
                                 0.0f, mastering::millisecondOptions())),
      link(parameters().add("link", "Stereo Link", juce::NormalisableRange<float>(0.0f, 100.0f), 100.0f,
                            mastering::percentOptions(0.0))),
      detector(parameters().add("detector", "Detector", mastering::choiceRange(2), 0.0f,
                                mastering::choiceOptions({"Peak", "RMS"}))),
      sideChainFrequency(parameters().add("sc_hpf", "Side-chain HPF", mastering::skewedRange(0.0f, 500.0f, 100.0f),
                                          0.0f, mastering::switchableFrequencyOptions(sideChainOffBelowHz)))
{
}

const EffectDescriptor& CompressorEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.compressor", "Compressor", "Mastering", 1};
    return instance;
}

int CompressorEffect::lookaheadSamples() const noexcept
{
    const auto rate = getProcessSpec().sampleRate;
    const auto maximum = delayLine.getNumSamples() - 1;
    return std::clamp(static_cast<int>(std::lround(static_cast<double>(lookahead.getValue()) * 0.001 * rate)), 0,
                      std::max(0, maximum));
}

void CompressorEffect::prepareEffect(const juce::dsp::ProcessSpec& spec)
{
    channels.assign(static_cast<size_t>(spec.numChannels), {});
    const auto maximumDelay =
        static_cast<int>(std::ceil(static_cast<double>(maximumLookaheadMs) * 0.001 * spec.sampleRate));
    delayLine.setSize(static_cast<int>(spec.numChannels), maximumDelay + 1);
    rmsCoefficient = dynamics::timeCoefficient(rmsWindowMs, spec.sampleRate);
    averageCoefficient = dynamics::timeCoefficient(autoReleaseAverageMs, spec.sampleRate);
    sideChainCoefficientsFrequency = -1.0f;
    resetEffect();
}

void CompressorEffect::resetEffect()
{
    for (auto& channel : channels)
        channel = {};
    delayLine.clear();
    delayWritePosition = 0;
    latencySamples.store(lookaheadSamples(), std::memory_order_relaxed);
    gainReductionDb.store(0.0f, std::memory_order_relaxed);
}

void CompressorEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    auto& block = context.getOutputBlock();
    const auto numSamples = static_cast<int>(block.getNumSamples());
    const auto numChannels = std::min(block.getNumChannels(), channels.size());
    const auto delaySize = delayLine.getNumSamples();
    const auto delay = lookaheadSamples();
    latencySamples.store(delay, std::memory_order_relaxed);

    if (context.isBypassed || numChannels == 0 || delaySize == 0)
    {
        threshold.skip(numSamples);
        ratio.skip(numSamples);
        knee.skip(numSamples);
        makeup.skip(numSamples);
        mix.skip(numSamples);
        gainReductionDb.store(0.0f, std::memory_order_relaxed);

        // Keep the latency the same while bypassed, so the host's delay compensation stays right.
        for (int i = 0; i < numSamples && delaySize > 0; ++i)
        {
            const auto readPosition = (delayWritePosition - delay + delaySize) % delaySize;
            for (size_t channel = 0; channel < numChannels; ++channel)
            {
                auto* data = block.getChannelPointer(channel);
                auto* line = delayLine.getWritePointer(static_cast<int>(channel));
                line[delayWritePosition] = data[i];
                data[i] = line[readPosition];
            }
            delayWritePosition = (delayWritePosition + 1) % delaySize;
        }
        return;
    }

    const auto rate = getProcessSpec().sampleRate;
    const auto attackCoefficient = dynamics::timeCoefficient(static_cast<double>(attack.getValue()), rate);
    const auto releaseCoefficient = dynamics::timeCoefficient(static_cast<double>(release.getValue()), rate);
    const auto useAutoRelease = mastering::isOn(autoRelease);
    const auto useAutoMakeup = mastering::isOn(autoMakeup);
    const auto useRms = mastering::choiceIndex(detector) == 1;
    const auto linkAmount = static_cast<double>(link.getValue()) * 0.01;

    const auto filterFrequency = sideChainFrequency.getValue();
    const auto filterOn = filterFrequency >= sideChainOffBelowHz;
    if (filterOn && std::abs(filterFrequency - sideChainCoefficientsFrequency) > 1.0e-3f)
    {
        sideChainCoefficients =
            BiquadCoefficients::highPass(rate, static_cast<double>(filterFrequency), 0.70710678118654752);
        sideChainCoefficientsFrequency = filterFrequency;
    }

    double deepestReduction = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto thresholdDb = static_cast<double>(threshold.getNextValue());
        const auto ratioValue = static_cast<double>(ratio.getNextValue());
        const auto kneeDb = static_cast<double>(knee.getNextValue());
        auto makeupDb = static_cast<double>(makeup.getNextValue());
        const auto wetAmount = static_cast<double>(mix.getNextValue()) * 0.01;
        if (useAutoMakeup)
            makeupDb -= 0.5 * dynamics::compressorGainDb(0.0, thresholdDb, ratioValue, kneeDb);

        // Detector levels, then the stereo link.
        auto loudest = dynamics::silenceDb;
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto& state = channels[channel];
            auto x = static_cast<double>(block.getChannelPointer(channel)[i]);
            if (filterOn)
                x = state.sideChainFilter.process(sideChainCoefficients, x);
            if (useRms)
            {
                state.meanSquare = rmsCoefficient * state.meanSquare + (1.0 - rmsCoefficient) * x * x;
                state.level = dynamics::powerToDb(state.meanSquare);
            }
            else
            {
                state.level = dynamics::amplitudeToDb(std::abs(x));
            }
            loudest = std::max(loudest, state.level);
        }

        const auto readPosition = (delayWritePosition - delay + delaySize) % delaySize;
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto& state = channels[channel];
            const auto level = state.level + linkAmount * (loudest - state.level);
            const auto target = dynamics::compressorGainDb(level, thresholdDb, ratioValue, kneeDb);
            const auto releaseNow = useAutoRelease
                                        ? state.releaseState.next(state.envelope.envelopeDb, averageCoefficient,
                                                                  autoReleaseFastMs, autoReleaseSlowMs, rate)
                                        : releaseCoefficient;
            const auto gainChangeDb = state.envelope.next(target, attackCoefficient, releaseNow);
            deepestReduction = std::max(deepestReduction, -gainChangeDb);

            auto* data = block.getChannelPointer(channel);
            auto* line = delayLine.getWritePointer(static_cast<int>(channel));
            line[delayWritePosition] = data[i];
            const auto dry = static_cast<double>(line[readPosition]);
            const auto wet = dry * dynamics::dbToAmplitude(gainChangeDb + makeupDb);
            data[i] = static_cast<float>(dry + wetAmount * (wet - dry));
        }
        delayWritePosition = (delayWritePosition + 1) % delaySize;
    }

    gainReductionDb.store(static_cast<float>(deepestReduction), std::memory_order_relaxed);
}

GEDIT_REGISTER_EFFECT(CompressorEffect);

} // namespace gedit::dsp
