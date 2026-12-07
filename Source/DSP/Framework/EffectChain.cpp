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

#include "DSP/Framework/EffectChain.h"

#include <algorithm>

namespace gedit::dsp
{

namespace
{
const juce::Identifier slotType{"Slot"};
const juce::Identifier bypassedProperty{"bypassed"};
} // namespace

const juce::Identifier EffectChain::stateType{"EffectChain"};

EffectChain::~EffectChain() = default;

Effect& EffectChain::getEffect(int index) const noexcept
{
    jassert(juce::isPositiveAndBelow(index, size()));
    return *slots[static_cast<size_t>(index)]->effect;
}

Effect& EffectChain::add(std::unique_ptr<Effect> effect) { return insert(size(), std::move(effect)); }

Effect& EffectChain::insert(int index, std::unique_ptr<Effect> effect)
{
    jassert(effect != nullptr);
    auto slot = std::make_unique<Slot>();
    slot->effect = std::move(effect);
    if (prepared)
        prepareSlot(*slot);

    const auto position = slots.begin() + juce::jlimit(0, size(), index);
    return *(*slots.insert(position, std::move(slot)))->effect;
}

std::unique_ptr<Effect> EffectChain::remove(int index)
{
    if (!juce::isPositiveAndBelow(index, size()))
        return nullptr;

    const auto position = slots.begin() + index;
    auto effect = std::move((*position)->effect);
    slots.erase(position);
    return effect;
}

void EffectChain::move(int fromIndex, int toIndex)
{
    if (slots.empty())
        return;

    const auto from = juce::jlimit(0, size() - 1, fromIndex);
    const auto to = juce::jlimit(0, size() - 1, toIndex);
    const auto begin = slots.begin();
    if (from < to)
        std::rotate(begin + from, begin + from + 1, begin + to + 1);
    else if (to < from)
        std::rotate(begin + to, begin + from, begin + from + 1);
}

void EffectChain::clear() { slots.clear(); }

void EffectChain::setBypassed(int index, bool shouldBeBypassed) noexcept
{
    jassert(juce::isPositiveAndBelow(index, size()));
    if (juce::isPositiveAndBelow(index, size()))
        slots[static_cast<size_t>(index)]->bypassed.store(shouldBeBypassed, std::memory_order_relaxed);
}

bool EffectChain::isBypassed(int index) const noexcept
{
    jassert(juce::isPositiveAndBelow(index, size()));
    return juce::isPositiveAndBelow(index, size()) &&
           slots[static_cast<size_t>(index)]->bypassed.load(std::memory_order_relaxed);
}

void EffectChain::prepareSlot(Slot& slot)
{
    slot.effect->prepare(processSpec);
    slot.dryBuffer.setSize(static_cast<int>(processSpec.numChannels), static_cast<int>(processSpec.maximumBlockSize));
    slot.wet.reset(processSpec.sampleRate, bypassRampSeconds);
    slot.wet.setCurrentAndTargetValue(slot.bypassed.load(std::memory_order_relaxed) ? 0.0f : 1.0f);
}

void EffectChain::prepare(const juce::dsp::ProcessSpec& spec)
{
    processSpec = spec;
    prepared = true;
    for (auto& slot : slots)
        prepareSlot(*slot);
}

void EffectChain::reset()
{
    for (auto& slot : slots)
    {
        slot->effect->reset();
        slot->wet.setCurrentAndTargetValue(slot->bypassed.load(std::memory_order_relaxed) ? 0.0f : 1.0f);
    }
}

void EffectChain::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    // A replacing context's output already holds the input, so a bypassed context needs no work.
    if (context.isBypassed)
        return;

    auto& block = context.getOutputBlock();
    for (auto& slot : slots)
        processSlot(*slot, block);
}

void EffectChain::processSlot(Slot& slot, juce::dsp::AudioBlock<float>& block) noexcept
{
    const auto numSamples = block.getNumSamples();
    const auto numChannels = block.getNumChannels();
    const auto targetWet = slot.bypassed.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
    slot.wet.setTargetValue(targetWet);

    const auto fitsDryBuffer = numSamples <= static_cast<size_t>(slot.dryBuffer.getNumSamples()) &&
                               numChannels <= static_cast<size_t>(slot.dryBuffer.getNumChannels());
    if (!fitsDryBuffer && slot.wet.isSmoothing())
    {
        jassertfalse; // block larger than prepared: switching bypass without a crossfade
        slot.wet.setCurrentAndTargetValue(targetWet);
    }

    juce::dsp::ProcessContextReplacing<float> slotContext(block);

    if (!slot.wet.isSmoothing())
    {
        if (slot.wet.getTargetValue() > 0.5f)
            slot.effect->process(slotContext);
        return;
    }

    auto dry =
        juce::dsp::AudioBlock<float>(slot.dryBuffer).getSubsetChannelBlock(0, numChannels).getSubBlock(0, numSamples);
    dry.copyFrom(block);
    slot.effect->process(slotContext);

    for (size_t i = 0; i < numSamples; ++i)
    {
        const auto wet = slot.wet.getNextValue();
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto* out = block.getChannelPointer(channel);
            const auto in = dry.getSample(static_cast<int>(channel), static_cast<int>(i));
            out[i] = in + wet * (out[i] - in);
        }
    }
}

int EffectChain::getLatencySamples() const noexcept
{
    int total = 0;
    for (const auto& slot : slots)
        total += slot->effect->getLatencySamples();
    return total;
}

double EffectChain::getTailSeconds() const noexcept
{
    double longest = 0.0;
    for (const auto& slot : slots)
        longest = std::max(longest, slot->effect->getTailSeconds());
    return longest;
}

juce::ValueTree EffectChain::getState() const
{
    juce::ValueTree state(stateType);
    for (const auto& slot : slots)
    {
        juce::ValueTree slotState(slotType, {{bypassedProperty, slot->bypassed.load(std::memory_order_relaxed)}});
        slotState.appendChild(slot->effect->getState(), nullptr);
        state.appendChild(slotState, nullptr);
    }
    return state;
}

juce::Result EffectChain::setState(const juce::ValueTree& state, const EffectRegistry& registry)
{
    if (!state.hasType(stateType))
        return juce::Result::fail("The saved effect chain is missing or damaged.");

    std::vector<std::unique_ptr<Slot>> newSlots;
    juce::StringArray problems;

    for (const auto& slotState : state)
    {
        if (!slotState.hasType(slotType))
            continue;

        const auto effectState = slotState.getChildWithName(Effect::stateType);
        const auto typeId = Effect::getTypeId(effectState);
        auto effect = registry.create(typeId);
        if (effect == nullptr)
        {
            problems.add("Unknown effect \"" + typeId + "\" was left out.");
            continue;
        }

        if (const auto result = effect->setState(effectState); result.failed())
            problems.add(result.getErrorMessage());

        auto slot = std::make_unique<Slot>();
        slot->effect = std::move(effect);
        slot->bypassed.store(static_cast<bool>(slotState[bypassedProperty]), std::memory_order_relaxed);
        newSlots.push_back(std::move(slot));
    }

    slots = std::move(newSlots);
    if (prepared)
        for (auto& slot : slots)
            prepareSlot(*slot);

    return problems.isEmpty() ? juce::Result::ok() : juce::Result::fail(problems.joinIntoString("\n"));
}

} // namespace gedit::dsp
