/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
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

#include "DSP/Effects/Utility/GainEffect.h"

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Primitives/Gain.h"

#include <cmath>

namespace gedit::dsp::effects
{

namespace
{
ParameterOptions gainOptions()
{
    ParameterOptions options;
    options.unit = "dB";
    options.valueToText = [](float db)
    { return db <= GainEffect::minimumGainDb ? juce::String("-inf dB") : juce::String(db, 1) + " dB"; };
    return options;
}

ParameterOptions panOptions()
{
    ParameterOptions options;
    // Ableton-style labels: "C", "50L", "100R".
    options.valueToText = [](float value)
    {
        const auto percent = juce::roundToInt(std::abs(value) * 100.0f);
        if (percent == 0)
            return juce::String("C");
        return juce::String(percent) + (value < 0.0f ? "L" : "R");
    };
    options.textToValue = [](const juce::String& text)
    {
        const auto trimmed = text.trim().toUpperCase();
        const auto amount = trimmed.getFloatValue() / 100.0f;
        if (trimmed.endsWith("L"))
            return -(trimmed == "L" ? 1.0f : amount);
        if (trimmed.endsWith("R"))
            return trimmed == "R" ? 1.0f : amount;
        return trimmed == "C" ? 0.0f : trimmed.getFloatValue();
    };
    return options;
}

float gainFromDecibels(float db) noexcept { return decibelsToGain(db, GainEffect::minimumGainDb); }
} // namespace

GainEffect::GainEffect()
    : gain(parameters().add("gain", "Gain", juce::NormalisableRange<float>(minimumGainDb, maximumGainDb), 0.0f,
                            gainOptions())),
      pan(parameters().add("pan", "Pan", juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f, panOptions()))
{
}

const EffectDescriptor& GainEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.gain", "Gain", "Utility", 1};
    return instance;
}

void GainEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    const auto numSamples = block.getNumSamples();
    const auto numChannels = block.getNumChannels();

    if (context.isBypassed)
    {
        // Keep the ramps moving so un-bypassing doesn't start from a stale value.
        gain.skip(static_cast<int>(numSamples));
        pan.skip(static_cast<int>(numSamples));
        return;
    }

    gain.updateTarget();
    pan.updateTarget();

    // Pan only applies to the first two channels of stereo (or wider) material.
    const auto stereo = numChannels >= 2;

    if (!gain.isSmoothing() && !pan.isSmoothing())
    {
        // Steady state: one gain per channel for the whole block (exactly 1 at 0 dB and centre pan).
        const auto level = gainFromDecibels(gain.getCurrentValue());
        const auto balance = constantPowerBalance(pan.getCurrentValue());
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto channelGain = level;
            if (stereo && channel < 2)
                channelGain *= channel == 0 ? balance.left : balance.right;
            block.getSingleChannelBlock(channel).multiplyBy(channelGain);
        }
        return;
    }

    for (size_t i = 0; i < numSamples; ++i)
    {
        const auto level = gainFromDecibels(gain.getNextValue());
        const auto balance = constantPowerBalance(pan.getNextValue());
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto channelGain = level;
            if (stereo && channel < 2)
                channelGain *= channel == 0 ? balance.left : balance.right;
            block.getChannelPointer(channel)[i] *= channelGain;
        }
    }
}

GEDIT_REGISTER_EFFECT(GainEffect);

} // namespace gedit::dsp::effects
