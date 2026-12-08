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

#include "DSP/Restoration/Restoration.h"

#include <array>
#include <cmath>

namespace gedit::dsp
{

namespace
{

const juce::Identifier settingsType{"RestorationSettings"};
const juce::Identifier humFrequencyId{"humFrequency"};
const juce::Identifier preserveTransientsId{"preserveTransients"};
const juce::Identifier outputTrimDbId{"outputTrimDb"};

constexpr std::array<RestoreModule, 5> allModules{RestoreModule::declick, RestoreModule::decrackle,
                                                  RestoreModule::dehiss, RestoreModule::dehum, RestoreModule::declip};

/** The stable key of a module in saved settings (never change these). */
juce::String moduleKey(RestoreModule module)
{
    switch (module)
    {
        case RestoreModule::declick: return "declick";
        case RestoreModule::decrackle: return "decrackle";
        case RestoreModule::dehiss: return "dehiss";
        case RestoreModule::dehum: return "dehum";
        case RestoreModule::declip: return "declip";
    }
    return "declick";
}

void enable(RestoreModuleSettings& module, float strength)
{
    module.enabled = true;
    module.strength = juce::jlimit(0.0f, 1.0f, strength);
}

float readFloat(const juce::ValueTree& tree, const juce::Identifier& id, float fallback, float low, float high)
{
    const auto value = tree.getProperty(id);
    if (value.isVoid() || !(value.isDouble() || value.isInt() || value.isInt64() || value.isString()))
        return fallback;
    const auto number = static_cast<float>(static_cast<double>(value));
    return std::isfinite(number) ? juce::jlimit(low, high, number) : fallback;
}

bool readBool(const juce::ValueTree& tree, const juce::Identifier& id, bool fallback)
{
    const auto value = tree.getProperty(id);
    return value.isVoid() ? fallback : static_cast<bool>(value);
}

} // namespace

RestoreModuleSettings& RestorationSettings::get(RestoreModule module) noexcept
{
    switch (module)
    {
        case RestoreModule::declick: return declick;
        case RestoreModule::decrackle: return decrackle;
        case RestoreModule::dehiss: return dehiss;
        case RestoreModule::dehum: return dehum;
        case RestoreModule::declip: return declip;
    }
    return declick;
}

const RestoreModuleSettings& RestorationSettings::get(RestoreModule module) const noexcept
{
    return const_cast<RestorationSettings*>(this)->get(module);
}

juce::ValueTree RestorationSettings::toValueTree() const
{
    juce::ValueTree tree(settingsType);
    for (auto module : allModules)
    {
        const auto& m = get(module);
        tree.setProperty(juce::Identifier(moduleKey(module) + "Enabled"), m.enabled, nullptr);
        tree.setProperty(juce::Identifier(moduleKey(module) + "Strength"), static_cast<double>(m.strength), nullptr);
    }
    tree.setProperty(humFrequencyId, static_cast<double>(humFrequency), nullptr);
    tree.setProperty(preserveTransientsId, preserveTransients, nullptr);
    tree.setProperty(outputTrimDbId, static_cast<double>(outputTrimDb), nullptr);
    return tree;
}

RestorationSettings RestorationSettings::fromValueTree(const juce::ValueTree& tree)
{
    RestorationSettings settings;
    if (!tree.isValid())
        return settings;

    for (auto module : allModules)
    {
        auto& m = settings.get(module);
        m.enabled = readBool(tree, juce::Identifier(moduleKey(module) + "Enabled"), m.enabled);
        m.strength = readFloat(tree, juce::Identifier(moduleKey(module) + "Strength"), m.strength, 0.0f, 1.0f);
    }
    settings.humFrequency = readFloat(tree, humFrequencyId, settings.humFrequency, 0.0f, 500.0f);
    settings.preserveTransients = readBool(tree, preserveTransientsId, settings.preserveTransients);
    settings.outputTrimDb = readFloat(tree, outputTrimDbId, settings.outputTrimDb, -24.0f, 24.0f);
    return settings;
}

RestorationSettings getSettingsForMode(RestoreMode mode, const QualityReport* assessment)
{
    RestorationSettings s;
    switch (mode)
    {
        case RestoreMode::automatic:
        {
            if (assessment == nullptr)
            {
                // Nothing measured: a light, safe clean-up.
                enable(s.declick, 0.4f);
                enable(s.dehiss, 0.3f);
                return s;
            }

            const auto& r = *assessment;
            if (r.clicksPerMinute > 3.0f)
                enable(s.declick, juce::jlimit(0.3f, 0.9f, 0.3f + r.clicksPerMinute / 200.0f));
            if (r.crackleLevel > 0.15f)
                enable(s.decrackle, juce::jlimit(0.2f, 0.9f, 0.2f + 0.7f * r.crackleLevel));
            if (r.hissLevel > 0.2f)
                enable(s.dehiss, juce::jlimit(0.2f, 0.8f, 0.2f + 0.6f * r.hissLevel));
            if (r.humFrequency > 0.0f && r.humLevelDb > -75.0f)
            {
                enable(s.dehum, juce::jlimit(0.3f, 1.0f, (r.humLevelDb + 75.0f) / 40.0f));
                s.humFrequency = r.humFrequency < 55.0f ? 50.0f : 60.0f;
            }
            if (r.clippedPercent > 0.01f || r.clippedRegions > 10)
                enable(s.declip, juce::jlimit(0.3f, 0.8f, 0.3f + r.clippedPercent / 5.0f));
            return s;
        }
        case RestoreMode::vinyl:
            enable(s.declick, 0.6f);
            enable(s.decrackle, 0.5f);
            enable(s.dehiss, 0.3f);
            return s;
        case RestoreMode::tape:
            enable(s.declick, 0.2f);
            enable(s.dehiss, 0.6f);
            enable(s.dehum, 0.5f);
            return s;
        case RestoreMode::oldMp3:
            enable(s.declip, 0.5f);
            enable(s.dehiss, 0.2f);
            return s;
        case RestoreMode::cdDigital:
            enable(s.declip, 0.6f);
            enable(s.declick, 0.2f);
            return s;
        case RestoreMode::gentle:
            enable(s.declick, 0.3f);
            enable(s.dehiss, 0.25f);
            return s;
        case RestoreMode::custom: return s; // the user's own settings start from all-off
    }
    return s;
}

juce::String getModeName(RestoreMode mode)
{
    switch (mode)
    {
        case RestoreMode::automatic: return "Automatic";
        case RestoreMode::vinyl: return "Vinyl";
        case RestoreMode::tape: return "Tape";
        case RestoreMode::oldMp3: return "Old MP3";
        case RestoreMode::cdDigital: return "CD / Digital";
        case RestoreMode::gentle: return "Gentle";
        case RestoreMode::custom: return "Custom";
    }
    return {};
}

juce::String getModuleName(RestoreModule module)
{
    switch (module)
    {
        case RestoreModule::declick: return "De-click";
        case RestoreModule::decrackle: return "De-crackle";
        case RestoreModule::dehiss: return "De-hiss";
        case RestoreModule::dehum: return "De-hum";
        case RestoreModule::declip: return "De-clip";
    }
    return {};
}

juce::String getModuleDescription(RestoreModule module)
{
    switch (module)
    {
        case RestoreModule::declick:
            return "Finds clicks and pops from scratches and dust and rebuilds the audio underneath them. "
                   "Strength sets how small a click it goes after.";
        case RestoreModule::decrackle:
            return "Smooths the dense, fine crackle of worn records without dulling drums. "
                   "Strength sets how much it removes.";
        case RestoreModule::dehiss:
            return "Lowers steady background hiss from tape and old transfers while keeping the music clear. "
                   "Strength sets how far the noise is pushed down.";
        case RestoreModule::dehum:
            return "Removes mains hum (50 or 60 Hz) and its overtones with very narrow filters that follow it. "
                   "Strength sets how many overtones and how deep.";
        case RestoreModule::declip:
            return "Redraws the flattened peaks of clipped audio and turns the output down just enough to fit "
                   "them. Strength sets how readily a flat top counts as clipped.";
    }
    return {};
}

} // namespace gedit::dsp
