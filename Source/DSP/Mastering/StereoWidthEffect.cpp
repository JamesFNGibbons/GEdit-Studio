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

#include "DSP/Mastering/StereoWidthEffect.h"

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
constexpr float bassMonoOffBelowHz = 10.0f;
constexpr double bassMonoFadeMs = 20.0;

ParameterOptions balanceOptions()
{
    auto options = mastering::percentOptions();
    options.valueToText = [](float value)
    {
        const auto percent = juce::roundToInt(std::abs(value));
        if (percent == 0)
            return juce::String("Centre");
        return juce::String(percent) + (value < 0.0f ? "% Mid" : "% Side");
    };
    options.textToValue = [](const juce::String& text)
    {
        const auto trimmed = text.trim().toLowerCase();
        if (trimmed.startsWith("c"))
            return 0.0f;
        const auto amount = std::abs(trimmed.getFloatValue());
        if (trimmed.contains("mid") || trimmed.endsWith("m"))
            return -amount;
        if (trimmed.contains("side") || trimmed.endsWith("s"))
            return amount;
        return trimmed.getFloatValue();
    };
    return options;
}
} // namespace

StereoWidthEffect::StereoWidthEffect()
    : width(parameters().add("width", "Width", juce::NormalisableRange<float>(0.0f, 200.0f), 100.0f,
                             mastering::percentOptions())),
      bassMono(parameters().add("bass_mono", "Bass Mono", mastering::skewedRange(0.0f, 500.0f, 120.0f), 0.0f,
                                mastering::switchableFrequencyOptions(bassMonoOffBelowHz))),
      balance(parameters().add("balance", "M/S Balance", juce::NormalisableRange<float>(-100.0f, 100.0f), 0.0f,
                               balanceOptions()))
{
}

const EffectDescriptor& StereoWidthEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.width", "Stereo Width", "Mastering", 1};
    return instance;
}

void StereoWidthEffect::prepareEffect(const juce::dsp::ProcessSpec& spec)
{
    fadeCoefficient = dynamics::timeCoefficient(bassMonoFadeMs, spec.sampleRate);
    sideFilterFrequency = -1.0f;
    resetEffect();
}

void StereoWidthEffect::resetEffect()
{
    sideFilterState.reset();
    bassMonoAmount = bassMono.getValue() >= bassMonoOffBelowHz ? 1.0 : 0.0;
}

void StereoWidthEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    auto& block = context.getOutputBlock();
    const auto numSamples = static_cast<int>(block.getNumSamples());

    if (context.isBypassed || block.getNumChannels() < 2 || getProcessSpec().sampleRate <= 0.0)
    {
        width.skip(numSamples);
        balance.skip(numSamples);
        return;
    }

    const auto rate = getProcessSpec().sampleRate;
    const auto frequency = bassMono.getValue();
    const auto bassMonoOn = frequency >= bassMonoOffBelowHz;
    const auto amountTarget = bassMonoOn ? 1.0 : 0.0;
    if (bassMonoOn && std::abs(frequency - sideFilterFrequency) > 1.0e-3f)
    {
        sideFilter.setFrequency(rate, static_cast<double>(frequency));
        sideFilterFrequency = frequency;
    }

    width.updateTarget();
    balance.updateTarget();
    const auto neutral = !width.isSmoothing() && !balance.isSmoothing() && !bassMonoOn && bassMonoAmount <= 0.0 &&
                         std::abs(width.getCurrentValue() - 100.0f) < 1.0e-4f &&
                         std::abs(balance.getCurrentValue()) < 1.0e-4f;
    if (neutral)
        return; // bit-exact passthrough

    if (bassMonoAmount <= 0.0 && bassMonoOn)
        sideFilterState.reset(); // fading in from silence: start the filter clean

    auto* left = block.getChannelPointer(0);
    auto* right = block.getChannelPointer(1);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto sideScale = static_cast<double>(width.getNextValue()) * 0.01;
        const auto gains = constantPowerBalance(balance.getNextValue() * 0.01f);

        const auto l = static_cast<double>(left[i]);
        const auto r = static_cast<double>(right[i]);
        auto mid = (l + r) * 0.5;
        auto side = (l - r) * 0.5;

        bassMonoAmount = amountTarget + (bassMonoAmount - amountTarget) * fadeCoefficient;
        if (std::abs(bassMonoAmount - amountTarget) < 1.0e-6)
            bassMonoAmount = amountTarget;
        if (bassMonoAmount > 0.0)
            side += bassMonoAmount * (sideFilterState.highOnly(sideFilter, side) - side);

        mid *= static_cast<double>(gains.left);
        side *= sideScale * static_cast<double>(gains.right);
        left[i] = static_cast<float>(mid + side);
        right[i] = static_cast<float>(mid - side);
    }
}

GEDIT_REGISTER_EFFECT(StereoWidthEffect);

} // namespace gedit::dsp
