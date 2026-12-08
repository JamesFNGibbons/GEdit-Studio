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

#include "DSP/Mastering/SaturationEffect.h"

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/MasteringParameters.h"
#include "DSP/Primitives/Gain.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gedit::dsp
{

namespace
{
constexpr float tubeBias = 0.3f;
constexpr float tubeOffset = 0.29131261245159090582f;       // tanh(tubeBias)
constexpr float tubeSlope = 1.0f - tubeOffset * tubeOffset; // the biased curve's slope at zero
constexpr double dcBlockerHz = 5.0;

using Oversampler = juce::dsp::Oversampling<float>;

std::unique_ptr<Oversampler> makeOversampler(size_t numChannels, size_t powerOfTwo, size_t maximumBlockSize)
{
    auto oversampler =
        std::make_unique<Oversampler>(numChannels, powerOfTwo, Oversampler::filterHalfBandFIREquiripple, true, true);
    oversampler->initProcessing(maximumBlockSize);
    return oversampler;
}

int latencyOf(const Oversampler& oversampler)
{
    return static_cast<int>(std::lround(static_cast<double>(oversampler.getLatencyInSamples())));
}
} // namespace

SaturationEffect::SaturationEffect()
    : drive(parameters().add("drive", "Drive", juce::NormalisableRange<float>(0.0f, 36.0f), 6.0f,
                             mastering::decibelOptions())),
      type(parameters().add("type", "Type", mastering::choiceRange(3), 0.0f,
                            mastering::choiceOptions({"Tape", "Tube", "Soft Clip"}))),
      mix(parameters().add("mix", "Mix", juce::NormalisableRange<float>(0.0f, 100.0f), 100.0f,
                           mastering::percentOptions())),
      output(parameters().add("output", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f), 0.0f,
                              mastering::decibelOptions())),
      oversampling(parameters().add("oversampling", "Oversampling", mastering::choiceRange(2), 1.0f,
                                    mastering::choiceOptions({"2x", "4x"})))
{
}

SaturationEffect::~SaturationEffect() = default;

const EffectDescriptor& SaturationEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.saturation", "Saturation", "Mastering", 1};
    return instance;
}

float SaturationEffect::shape(Type curve, float x) noexcept
{
    switch (curve)
    {
        case Type::tube:
        {
            // A biased tanh: softer on one side than the other, which adds even harmonics. Normalised so its slope
            // at zero is 1, like the others.
            return (std::tanh(x + tubeBias) - tubeOffset) / tubeSlope;
        }
        case Type::softClip:
        {
            // x - 4/27 x^3 reaches exactly 1 with zero slope at x = 1.5, then holds.
            if (x >= 1.5f)
                return 1.0f;
            if (x <= -1.5f)
                return -1.0f;
            return x - (4.0f / 27.0f) * x * x * x;
        }
        case Type::tape:
        default: return std::tanh(x);
    }
}

//======================================================================================================================
void SaturationEffect::prepareEffect(const juce::dsp::ProcessSpec& spec)
{
    const auto numChannels = static_cast<size_t>(spec.numChannels);
    const auto maximumBlock = static_cast<size_t>(spec.maximumBlockSize);
    oversampler2x = makeOversampler(numChannels, 1, maximumBlock);
    oversampler4x = makeOversampler(numChannels, 2, maximumBlock);

    const auto latency2x = latencyOf(*oversampler2x);
    const auto latency4x = latencyOf(*oversampler4x);
    latency = std::max(latency2x, latency4x);
    padding2x = latency - latency2x;
    padding4x = latency - latency4x;

    const auto channels = static_cast<int>(spec.numChannels);
    dryDelay.setSize(channels, latency + 1);
    dryScratch.setSize(channels, static_cast<int>(spec.maximumBlockSize));
    paddingDelay.setSize(channels, std::max(padding2x, padding4x) + 1);
    driveGains.assign(maximumBlock, 1.0f);
    dcInput.assign(numChannels, 0.0);
    dcOutput.assign(numChannels, 0.0);
    dcCoefficient = std::exp(-2.0 * std::numbers::pi * dcBlockerHz / spec.sampleRate);
    resetEffect();
}

void SaturationEffect::resetEffect()
{
    if (oversampler2x != nullptr)
        oversampler2x->reset();
    if (oversampler4x != nullptr)
        oversampler4x->reset();
    dryDelay.clear();
    paddingDelay.clear();
    dryWritePosition = paddingWritePosition = 0;
    std::fill(dcInput.begin(), dcInput.end(), 0.0);
    std::fill(dcOutput.begin(), dcOutput.end(), 0.0);
    activeOversampling = mastering::choiceIndex(oversampling);
}

void SaturationEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    auto& block = context.getOutputBlock();
    const auto numSamples = static_cast<int>(block.getNumSamples());
    const auto numChannels = std::min(block.getNumChannels(), dcInput.size());
    if (numChannels == 0 || oversampler2x == nullptr || numSamples > dryScratch.getNumSamples())
        return;

    // The dry path: delayed by the latency, for the mix and while bypassed.
    const auto drySize = dryDelay.getNumSamples();
    for (size_t channel = 0; channel < numChannels; ++channel)
    {
        const auto* input = block.getChannelPointer(channel);
        auto* line = dryDelay.getWritePointer(static_cast<int>(channel));
        auto* dry = dryScratch.getWritePointer(static_cast<int>(channel));
        auto position = dryWritePosition;
        for (int i = 0; i < numSamples; ++i)
        {
            line[position] = input[i];
            dry[i] = line[(position - latency + drySize) % drySize];
            position = (position + 1) % drySize;
        }
    }
    dryWritePosition = (dryWritePosition + numSamples) % drySize;

    if (context.isBypassed)
    {
        drive.skip(numSamples);
        mix.skip(numSamples);
        output.skip(numSamples);
        for (size_t channel = 0; channel < numChannels; ++channel)
            juce::FloatVectorOperations::copy(block.getChannelPointer(channel),
                                              dryScratch.getReadPointer(static_cast<int>(channel)), numSamples);
        return;
    }

    // Switching the factor restarts the other path from silence (a short, rare discontinuity).
    const auto chosen = std::clamp(mastering::choiceIndex(oversampling), 0, 1);
    if (chosen != activeOversampling)
    {
        (chosen == 0 ? oversampler2x : oversampler4x)->reset();
        paddingDelay.clear();
        paddingWritePosition = 0;
        activeOversampling = chosen;
    }
    auto& oversampler = chosen == 0 ? *oversampler2x : *oversampler4x;
    const auto padding = chosen == 0 ? padding2x : padding4x;
    const auto curve = static_cast<Type>(std::clamp(mastering::choiceIndex(type), 0, 2));

    for (int i = 0; i < numSamples; ++i)
        driveGains[static_cast<size_t>(i)] = decibelsToGain(drive.getNextValue());

    // The wet path: up, shape, down (in place).
    auto wetBlock = block.getSubsetChannelBlock(0, numChannels);
    auto upsampled = oversampler.processSamplesUp(juce::dsp::AudioBlock<const float>(wetBlock));
    const auto factor = oversampler.getOversamplingFactor();
    const auto upsampledLength = upsampled.getNumSamples();
    for (size_t channel = 0; channel < numChannels; ++channel)
    {
        auto* data = upsampled.getChannelPointer(channel);
        for (size_t j = 0; j < upsampledLength; ++j)
            data[j] = shape(curve, data[j] * driveGains[j / factor]);
    }
    oversampler.processSamplesDown(wetBlock);

    // Pad to the common latency, remove DC, then mix with the aligned dry signal.
    const auto paddingSize = paddingDelay.getNumSamples();
    for (int i = 0; i < numSamples; ++i)
    {
        const auto wetAmount = mix.getNextValue() * 0.01f;
        const auto outputGain = decibelsToGain(output.getNextValue());
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto* data = block.getChannelPointer(channel);
            auto wet = data[i];
            if (padding > 0)
            {
                auto* line = paddingDelay.getWritePointer(static_cast<int>(channel));
                line[paddingWritePosition] = wet;
                wet = line[(paddingWritePosition - padding + paddingSize) % paddingSize];
            }

            auto& previousInput = dcInput[channel];
            auto& previousOutput = dcOutput[channel];
            const auto blocked = static_cast<double>(wet) - previousInput + dcCoefficient * previousOutput;
            previousInput = static_cast<double>(wet);
            previousOutput = blocked;

            const auto dry = dryScratch.getSample(static_cast<int>(channel), i);
            data[i] = (dry + wetAmount * (static_cast<float>(blocked) - dry)) * outputGain;
        }
        if (padding > 0)
            paddingWritePosition = (paddingWritePosition + 1) % paddingSize;
    }
}

GEDIT_REGISTER_EFFECT(SaturationEffect);

} // namespace gedit::dsp
