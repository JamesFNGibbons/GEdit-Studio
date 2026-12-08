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

#include "Engine/Mastering/MasteringDevices.h"

#include "Engine/DeviceChain.h"

#include <cmath>

namespace gedit::engine::mastering
{

namespace
{
/** Lower case, letters and digits only. */
juce::String normalised(const juce::String& s)
{
    return s.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789");
}

/** The first whole number in `s`, or -1. */
int firstNumberIn(const juce::String& s)
{
    const auto start = s.indexOfAnyOf("0123456789");
    if (start < 0)
        return -1;
    return s.substring(start).initialSectionContainingOnly("0123456789").getIntValue();
}

/** True for parameters shown in percent (a proportion's range going past 1). */
bool isPercent(const dsp::Parameter& parameter)
{
    return parameter.getUnit() == "%" || parameter.getRange().end > 1.5f;
}

bool isSwitch(const dsp::Parameter& parameter)
{
    const auto& range = parameter.getRange();
    return juce::approximatelyEqual(range.start, 0.0f) && juce::approximatelyEqual(range.end, 1.0f) &&
           range.interval >= 1.0f;
}
} // namespace

dsp::Parameter* find(const dsp::Effect& effect, Role role)
{
    const auto& p = effect.parameters();
    switch (role)
    {
        case Role::limiterGain: return DeviceChain::findParameter(p, {"gain", "inputGain", "input", "drive", "boost"});
        case Role::limiterCeiling:
            return DeviceChain::findParameter(p,
                                              {"ceiling", "ceilingDb", "outputCeiling", "truePeakCeiling", "output"});
        case Role::compThreshold: return DeviceChain::findParameter(p, {"threshold", "thresholdDb", "thresh"});
        case Role::compRatio: return DeviceChain::findParameter(p, {"ratio"});
        case Role::compAttack: return DeviceChain::findParameter(p, {"attack", "attackMs"});
        case Role::compRelease: return DeviceChain::findParameter(p, {"release", "releaseMs"});
        case Role::compMakeup: return DeviceChain::findParameter(p, {"makeup", "makeupGain", "makeupDb", "output"});
        case Role::multibandAmount: return DeviceChain::findParameter(p, {"amount", "depth", "intensity", "mix"});
        case Role::widthAmount: return DeviceChain::findParameter(p, {"width", "stereoWidth", "amount"});
        case Role::bassMonoFrequency:
            return DeviceChain::findParameter(p, {"bassMono", "bassMonoFreq", "bassMonoFrequency", "bassMonoHz",
                                                  "monoBelow", "monoFreq", "monoFrequency"});
        case Role::bassMonoEnabled: return DeviceChain::findParameter(p, {"bassMonoOn", "bassMonoEnabled", "monoBass"});
        case Role::saturationDrive: return DeviceChain::findParameter(p, {"drive", "driveDb", "amount"});
        case Role::saturationMix: return DeviceChain::findParameter(p, {"mix", "dryWet", "wet", "blend"});
        case Role::gain: return DeviceChain::findParameter(p, {"gain"});
    }
    return nullptr;
}

bool set(dsp::Effect& effect, Role role, float value)
{
    auto* parameter = find(effect, role);
    if (parameter == nullptr)
        return false;

    switch (role)
    {
        case Role::multibandAmount:
        case Role::widthAmount:
        case Role::saturationMix: parameter->setValue(isPercent(*parameter) ? value * 100.0f : value); break;
        case Role::bassMonoEnabled: parameter->setValue(value > 0.5f ? 1.0f : 0.0f); break;
        case Role::limiterGain:
        case Role::limiterCeiling:
        case Role::compThreshold:
        case Role::compRatio:
        case Role::compAttack:
        case Role::compRelease:
        case Role::compMakeup:
        case Role::bassMonoFrequency:
        case Role::saturationDrive:
        case Role::gain: parameter->setValue(value); break;
    }
    return true;
}

dsp::Parameter* findEqBand(const dsp::Effect& eq, int band, EqField field)
{
    for (auto& parameter : eq.parameters())
    {
        const auto id = normalised(parameter.getId());
        if (firstNumberIn(id) != band)
            continue;
        const auto letters = id.removeCharacters("0123456789");
        switch (field)
        {
            case EqField::frequency:
                if (letters.contains("freq") || letters.endsWith("hz"))
                    return &parameter;
                break;
            case EqField::gain:
                if (letters.contains("gain"))
                    return &parameter;
                break;
            case EqField::q:
                if ((letters.endsWith("q") && !letters.contains("freq")) || letters.contains("width") ||
                    letters.contains("bandwidth"))
                    return &parameter;
                break;
            case EqField::type:
                if (letters.contains("type") || letters.contains("shape") || letters.contains("mode") ||
                    letters.contains("filter"))
                    return &parameter;
                break;
            case EqField::enabled:
                if ((letters.contains("on") || letters.contains("enable") || letters.contains("active")) &&
                    isSwitch(parameter))
                    return &parameter;
                break;
        }
    }
    return nullptr;
}

int countEqBands(const dsp::Effect& eq)
{
    int bands = 0;
    for (int band = 1; band <= 16; ++band)
        if (findEqBand(eq, band, EqField::frequency) != nullptr)
            bands = band;
    return bands;
}

bool setChoiceByText(dsp::Parameter& parameter, std::initializer_list<std::initializer_list<const char*>> alternatives)
{
    const auto& range = parameter.getRange();
    const auto step = range.interval > 0.0f ? range.interval : 1.0f;
    const auto steps = juce::jlimit(0, 64, static_cast<int>(std::round((range.end - range.start) / step)));
    for (const auto& words : alternatives)
    {
        for (int i = 0; i <= steps; ++i)
        {
            const auto value = range.start + static_cast<float>(i) * step;
            const auto text = normalised(parameter.toText(value));
            bool all = true;
            for (const auto* word : words)
                all = all && text.contains(normalised(word));
            if (all)
            {
                parameter.setValue(value);
                return true;
            }
        }
    }
    return false;
}

std::optional<model::EffectSlot> makeSlot(const juce::String& typeId,
                                          const std::function<void(dsp::Effect&)>& configure,
                                          const dsp::EffectRegistry& registry)
{
    auto effect = registry.create(typeId);
    if (effect == nullptr)
        return std::nullopt;
    if (configure)
        configure(*effect);
    model::EffectSlot slot;
    slot.typeId = typeId;
    slot.state = effect->getState();
    return slot;
}

bool configureSlot(model::EffectSlot& slot, const std::function<void(dsp::Effect&)>& configure,
                   const dsp::EffectRegistry& registry)
{
    auto effect = registry.create(slot.typeId);
    if (effect == nullptr)
        return false;
    if (slot.state.isValid())
        (void)effect->setState(slot.state);
    if (configure)
        configure(*effect);
    slot.state = effect->getState();
    return true;
}

model::EffectChainState defaultMasterChain(const dsp::EffectRegistry& registry)
{
    model::EffectChainState chain;
    for (const auto* id : {eqId, compressorId, multibandId, widthId, saturationId, limiterId})
        if (auto slot = makeSlot(id, {}, registry))
            chain.slots.push_back(std::move(*slot));
    return chain;
}

} // namespace gedit::engine::mastering
