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

#include "Engine/DeviceChain.h"

#include <juce_dsp/juce_dsp.h>

namespace gedit::engine
{

namespace
{
const juce::Identifier parametersType{"Parameters"};
const juce::Identifier parameterType{"Parameter"};
const juce::Identifier idProperty{"id"};
const juce::Identifier valueProperty{"value"};
const juce::Identifier versionProperty{"version"};

/** Lower case, letters and digits only: "Band 1 Freq" and "band1_freq" both become "band1freq". */
juce::String normalised(const juce::String& s)
{
    return s.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789");
}
} // namespace

DeviceChain::DeviceChain(const model::EffectChainState& state, double rate, int blockSize,
                         const dsp::EffectRegistry& registry)
    : builtFrom(state),
      sampleRate(rate > 0.0 ? rate : 44100.0),
      maxBlockSize(juce::jmax(1, blockSize))
{
    effectIndexOfSlot.reserve(state.slots.size());
    for (const auto& slot : state.slots)
    {
        auto effect = registry.create(slot.typeId);
        if (effect == nullptr)
        {
            effectIndexOfSlot.push_back(-1); // unknown here: passes audio through
            continue;
        }
        // A state that doesn't load leaves the effect at its defaults; the model keeps the saved tree.
        if (slot.state.isValid())
            (void)effect->setState(slot.state);
        chain.add(std::move(effect));
        const auto index = chain.size() - 1;
        chain.setBypassed(index, !slot.enabled);
        effectIndexOfSlot.push_back(index);
    }

    chain.prepare({sampleRate, static_cast<juce::uint32>(maxBlockSize), 2});
    chain.reset();
}

bool DeviceChain::canUpdateTo(const model::EffectChainState& state) const noexcept
{
    return builtFrom.hasSameStructureAs(state);
}

void DeviceChain::update(const model::EffectChainState& state)
{
    jassert(canUpdateTo(state));
    if (!canUpdateTo(state))
        return;

    for (size_t i = 0; i < state.slots.size(); ++i)
    {
        const auto& slot = state.slots[i];
        const auto index = effectIndexOfSlot[i];
        if (index < 0)
            continue;
        // Only touch what changed, so an untouched device's ramps aren't restarted.
        if (!slot.state.isEquivalentTo(builtFrom.slots[i].state))
            applyState(chain.getEffect(index), slot.state);
        if (slot.enabled != builtFrom.slots[i].enabled)
            chain.setBypassed(index, !slot.enabled);
    }
    builtFrom = state;
}

void DeviceChain::applyState(dsp::Effect& effect, const juce::ValueTree& effectState)
{
    auto& parameters = effect.parameters();
    if (!effectState.isValid())
    {
        parameters.resetToDefaults();
        return;
    }

    const auto& descriptor = effect.getDescriptor();
    if (dsp::Effect::getTypeId(effectState) != descriptor.id ||
        static_cast<int>(effectState.getProperty(versionProperty, descriptor.version)) != descriptor.version)
    {
        (void)effect.setState(effectState); // migrates (briefly passing through the defaults)
        return;
    }

    const auto saved = effectState.getChildWithName(parametersType);
    for (auto& parameter : parameters)
    {
        auto value = parameter.getDefaultValue();
        for (int c = 0; c < saved.getNumChildren(); ++c)
        {
            const auto child = saved.getChild(c);
            if (child.hasType(parameterType) && child[idProperty].toString() == parameter.getId() &&
                child.hasProperty(valueProperty))
            {
                value = static_cast<float>(child[valueProperty]);
                break;
            }
        }
        parameter.setValue(value);
    }
}

dsp::Parameter* DeviceChain::findParameter(const dsp::ParameterSet& set, std::initializer_list<const char*> candidates)
{
    for (const auto* candidate : candidates)
    {
        const auto wanted = normalised(candidate);
        for (auto& parameter : set)
            if (normalised(parameter.getId()) == wanted || normalised(parameter.getName()) == wanted)
                return &parameter;
    }
    return nullptr;
}

void DeviceChain::process(juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept
{
    if (chain.size() == 0 || numSamples <= 0)
        return;

    const auto channels = static_cast<size_t>(juce::jmin(2, buffer.getNumChannels()));
    if (channels == 0 || startSample < 0 || startSample + numSamples > buffer.getNumSamples())
        return;

    juce::dsp::AudioBlock<float> block(buffer.getArrayOfWritePointers(), channels, static_cast<size_t>(startSample),
                                       static_cast<size_t>(numSamples));
    // Never more than the prepared block size in one go.
    for (int done = 0; done < numSamples;)
    {
        const auto n = juce::jmin(maxBlockSize, numSamples - done);
        auto part = block.getSubBlock(static_cast<size_t>(done), static_cast<size_t>(n));
        const juce::dsp::ProcessContextReplacing<float> context(part);
        chain.process(context);
        done += n;
    }
}

void DeviceChain::processOffline(juce::AudioBuffer<float>& buffer)
{
    const auto length = buffer.getNumSamples();
    if (isEmpty() || length <= 0)
        return;

    const auto latency = juce::jmax(0, getLatencySamples());
    juce::AudioBuffer<float> block(2, maxBlockSize);
    juce::AudioBuffer<float> out(buffer.getNumChannels(), length);
    out.clear();

    const auto total = length + latency;
    for (int done = 0; done < total;)
    {
        const auto n = juce::jmin(maxBlockSize, total - done);
        block.clear();
        // The input, then silence to flush what the latency holds back.
        const auto available = juce::jlimit(0, n, length - done);
        for (int ch = 0; ch < juce::jmin(2, buffer.getNumChannels()); ++ch)
            if (available > 0)
                block.copyFrom(ch, 0, buffer, ch, done, available);
        if (buffer.getNumChannels() == 1 && available > 0)
            block.copyFrom(1, 0, buffer, 0, done, available);
        process(block, 0, n);

        // Output sample i belongs at i - latency.
        auto destination = done - latency;
        auto source = 0;
        auto count = n;
        if (destination < 0)
        {
            source = -destination;
            count -= source;
            destination = 0;
        }
        count = juce::jmin(count, length - destination);
        for (int ch = 0; ch < out.getNumChannels() && count > 0; ++ch)
            out.copyFrom(ch, destination, block, juce::jmin(ch, 1), source, count);
        done += n;
    }

    buffer.makeCopyOf(out, true);
}

float DeviceChain::getGainReductionDb() const noexcept
{
    float total = 0.0f;
    for (int i = 0; i < chain.size(); ++i)
        if (!chain.isBypassed(i))
            total += juce::jmin(0.0f, chain.getEffect(i).getGainReductionDb());
    return total;
}

float DeviceChain::getGainReductionDb(int slotIndex) const noexcept
{
    if (slotIndex < 0 || static_cast<size_t>(slotIndex) >= effectIndexOfSlot.size())
        return 0.0f;
    const auto index = effectIndexOfSlot[static_cast<size_t>(slotIndex)];
    if (index < 0 || index >= chain.size() || chain.isBypassed(index))
        return 0.0f;
    return juce::jmin(0.0f, chain.getEffect(index).getGainReductionDb());
}

} // namespace gedit::engine
