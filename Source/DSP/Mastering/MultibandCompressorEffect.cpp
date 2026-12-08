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

#include "DSP/Mastering/MultibandCompressorEffect.h"

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/Dynamics.h"
#include "DSP/Mastering/MasteringParameters.h"
#include "DSP/Primitives/Gain.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr int crossoverUpdateInterval = 32;
constexpr double fadeMs = 5.0;
constexpr double minimumCrossoverSpacing = 1.2599210498948732; // a third of an octave

constexpr std::array<const char*, MultibandCompressorEffect::numBands> bandNames{"Low", "Mid", "High"};
constexpr std::array<float, MultibandCompressorEffect::numBands> defaultAttacks{20.0f, 10.0f, 5.0f};
constexpr std::array<float, MultibandCompressorEffect::numBands> defaultReleases{200.0f, 150.0f, 100.0f};

/** Moves `value` one step of a one-pole fade towards `target`, landing exactly on it once close. */
double fadeTowards(double value, double target, double coefficient) noexcept
{
    const auto next = target + (value - target) * coefficient;
    return std::abs(next - target) < 1.0e-6 ? target : next;
}
} // namespace

const char* MultibandCompressorEffect::bandPrefix(int band) noexcept
{
    switch (band)
    {
        case 0: return "low_";
        case 1: return "mid_";
        default: return "high_";
    }
}

MultibandCompressorEffect::MultibandCompressorEffect()
    : lowCrossover(parameters().add("xover_low", "Low/Mid Crossover", mastering::skewedRange(20.0f, 2000.0f, 200.0f),
                                    120.0f, mastering::frequencyOptions())),
      highCrossover(parameters().add("xover_high", "Mid/High Crossover",
                                     mastering::skewedRange(200.0f, 16000.0f, 2000.0f), 2500.0f,
                                     mastering::frequencyOptions())),
      bands(
          [this]
          {
              std::vector<BandParameters> list;
              list.reserve(numBands);
              auto& set = parameters();
              for (int band = 0; band < numBands; ++band)
              {
                  const auto index = static_cast<size_t>(band);
                  const juce::String prefix(bandPrefix(band));
                  const auto name = juce::String(bandNames[index]) + " ";
                  auto& thresholdParameter =
                      set.add(prefix + "threshold", name + "Threshold", juce::NormalisableRange<float>(-60.0f, 0.0f),
                              -18.0f, mastering::decibelOptions());
                  auto& ratioParameter =
                      set.add(prefix + "ratio", name + "Ratio", mastering::skewedRange(1.0f, 20.0f, 4.0f), 2.5f,
                              mastering::ratioOptions());
                  auto& attackParameter =
                      set.add(prefix + "attack", name + "Attack", mastering::skewedRange(0.05f, 250.0f, 10.0f),
                              defaultAttacks[index], mastering::millisecondOptions());
                  auto& releaseParameter =
                      set.add(prefix + "release", name + "Release", mastering::skewedRange(5.0f, 2500.0f, 150.0f),
                              defaultReleases[index], mastering::millisecondOptions());
                  auto& makeupParameter =
                      set.add(prefix + "makeup", name + "Makeup", juce::NormalisableRange<float>(-12.0f, 24.0f), 0.0f,
                              mastering::decibelOptions());
                  auto& soloParameter = set.add(prefix + "solo", name + "Solo", mastering::choiceRange(2), 0.0f,
                                                mastering::switchOptions());
                  auto& bypassParameter = set.add(prefix + "bypass", name + "Bypass", mastering::choiceRange(2), 0.0f,
                                                  mastering::switchOptions());
                  list.push_back({thresholdParameter, ratioParameter, attackParameter, releaseParameter,
                                  makeupParameter, soloParameter, bypassParameter});
              }
              return list;
          }()),
      knee(parameters().add("knee", "Knee", juce::NormalisableRange<float>(0.0f, 24.0f), 6.0f,
                            mastering::decibelOptions())),
      output(parameters().add("output", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f), 0.0f,
                              mastering::decibelOptions()))
{
}

const EffectDescriptor& MultibandCompressorEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.multiband", "Multiband Compressor", "Mastering", 1};
    return instance;
}

float MultibandCompressorEffect::getGainReductionDb(int band) const noexcept
{
    if (band < 0 || band >= numBands)
        return 0.0f;
    return gainReductionDb[static_cast<size_t>(band)].load(std::memory_order_relaxed);
}

//======================================================================================================================
void MultibandCompressorEffect::prepareEffect(const juce::dsp::ProcessSpec& spec)
{
    channels.assign(static_cast<size_t>(spec.numChannels), {});
    bandSignals.assign(static_cast<size_t>(spec.numChannels), {});
    fadeCoefficient = dynamics::timeCoefficient(fadeMs, spec.sampleRate);
    resetEffect();
}

void MultibandCompressorEffect::resetEffect()
{
    for (auto& channel : channels)
    {
        channel.lowSplit.reset();
        channel.highSplit.reset();
    }

    const auto anySolo =
        std::any_of(bands.begin(), bands.end(), [](const BandParameters& band) { return mastering::isOn(band.solo); });
    for (size_t band = 0; band < bandStates.size(); ++band)
    {
        auto& state = bandStates[band];
        state.envelopeDb = 0.0;
        state.bypassed = mastering::isOn(bands[band].bypass) ? 1.0 : 0.0;
        state.audible = !anySolo || mastering::isOn(bands[band].solo) ? 1.0 : 0.0;
        gainReductionDb[band].store(0.0f, std::memory_order_relaxed);
    }

    updateCrossovers(true);
    samplesUntilUpdate = 0;
}

void MultibandCompressorEffect::updateCrossovers(bool snap) noexcept
{
    const auto rate = getProcessSpec().sampleRate;
    if (rate <= 0.0)
        return;

    double low = 0.0, high = 0.0;
    if (snap)
    {
        low = static_cast<double>(lowCrossover.getCurrentValue());
        high = static_cast<double>(highCrossover.getCurrentValue());
    }
    else
    {
        lowCrossover.updateTarget();
        highCrossover.updateTarget();
        if (!lowCrossover.isSmoothing() && !highCrossover.isSmoothing())
            return;
        low = static_cast<double>(lowCrossover.skip(crossoverUpdateInterval));
        high = static_cast<double>(highCrossover.skip(crossoverUpdateInterval));
    }

    const auto nyquistLimit = 0.45 * rate;
    low = std::clamp(low, 10.0, nyquistLimit / minimumCrossoverSpacing);
    high = std::clamp(high, low * minimumCrossoverSpacing, nyquistLimit);
    lowFilters.setFrequency(rate, low);
    highFilters.setFrequency(rate, high);
}

//======================================================================================================================
void MultibandCompressorEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    auto& block = context.getOutputBlock();
    const auto numSamples = static_cast<int>(block.getNumSamples());
    const auto numChannels = std::min(block.getNumChannels(), channels.size());

    if (context.isBypassed || numChannels == 0)
    {
        lowCrossover.skip(numSamples);
        highCrossover.skip(numSamples);
        for (const auto& band : bands)
        {
            band.threshold.skip(numSamples);
            band.ratio.skip(numSamples);
            band.makeup.skip(numSamples);
        }
        knee.skip(numSamples);
        output.skip(numSamples);
        for (auto& reduction : gainReductionDb)
            reduction.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const auto rate = getProcessSpec().sampleRate;
    std::array<double, numBands> attackCoefficients{}, releaseCoefficients{}, bypassTargets{}, audibleTargets{};
    const auto anySolo =
        std::any_of(bands.begin(), bands.end(), [](const BandParameters& band) { return mastering::isOn(band.solo); });
    for (size_t band = 0; band < bands.size(); ++band)
    {
        attackCoefficients[band] = dynamics::timeCoefficient(static_cast<double>(bands[band].attack.getValue()), rate);
        releaseCoefficients[band] =
            dynamics::timeCoefficient(static_cast<double>(bands[band].release.getValue()), rate);
        bypassTargets[band] = mastering::isOn(bands[band].bypass) ? 1.0 : 0.0;
        audibleTargets[band] = !anySolo || mastering::isOn(bands[band].solo) ? 1.0 : 0.0;
    }

    std::array<double, numBands> deepest{}, peaks{}, gains{};

    for (int i = 0; i < numSamples; ++i)
    {
        if (samplesUntilUpdate <= 0)
        {
            updateCrossovers(false);
            samplesUntilUpdate = crossoverUpdateInterval;
        }
        --samplesUntilUpdate;

        // Split every channel and find each band's (stereo-linked) peak.
        peaks.fill(0.0);
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto& state = channels[channel];
            auto& split = bandSignals[channel];
            const auto x = static_cast<double>(block.getChannelPointer(channel)[i]);
            double low = 0.0, rest = 0.0;
            state.lowSplit.split(lowFilters, x, low, rest);
            state.highSplit.split(highFilters, rest, split[1], split[2]);
            split[0] = state.highSplit.phaseMatch(highFilters, low);
            for (size_t band = 0; band < split.size(); ++band)
                peaks[band] = std::max(peaks[band], std::abs(split[band]));
        }

        const auto kneeDb = static_cast<double>(knee.getNextValue());
        for (size_t band = 0; band < bands.size(); ++band)
        {
            const auto& bandParameters = bands[band];
            auto& state = bandStates[band];
            const auto thresholdDb = static_cast<double>(bandParameters.threshold.getNextValue());
            const auto ratio = static_cast<double>(bandParameters.ratio.getNextValue());
            const auto makeupDb = static_cast<double>(bandParameters.makeup.getNextValue());

            const auto target =
                dynamics::compressorGainDb(dynamics::amplitudeToDb(peaks[band]), thresholdDb, ratio, kneeDb);
            state.envelopeDb =
                dynamics::followGain(state.envelopeDb, target, attackCoefficients[band], releaseCoefficients[band]);
            state.bypassed = fadeTowards(state.bypassed, bypassTargets[band], fadeCoefficient);
            state.audible = fadeTowards(state.audible, audibleTargets[band], fadeCoefficient);

            const auto compressed = dynamics::dbToAmplitude(state.envelopeDb + makeupDb);
            gains[band] = (compressed + (1.0 - compressed) * state.bypassed) * state.audible;
            deepest[band] = std::max(deepest[band], -state.envelopeDb * (1.0 - state.bypassed));
        }

        const auto outputGain = static_cast<double>(decibelsToGain(output.getNextValue()));
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            const auto& split = bandSignals[channel];
            const auto y = split[0] * gains[0] + split[1] * gains[1] + split[2] * gains[2];
            block.getChannelPointer(channel)[i] = static_cast<float>(y * outputGain);
        }
    }

    for (size_t band = 0; band < deepest.size(); ++band)
        gainReductionDb[band].store(static_cast<float>(deepest[band]), std::memory_order_relaxed);
}

GEDIT_REGISTER_EFFECT(MultibandCompressorEffect);

} // namespace gedit::dsp
