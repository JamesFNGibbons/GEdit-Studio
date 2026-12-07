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

#include "DSP/Framework/ParameterSet.h"

namespace gedit::dsp
{

namespace
{
const juce::Identifier parameterType{"Parameter"};
const juce::Identifier idProperty{"id"};
const juce::Identifier valueProperty{"value"};
} // namespace

const juce::Identifier ParameterSet::treeType{"Parameters"};

Parameter* ParameterSet::find(const juce::String& id) const noexcept
{
    for (const auto& parameter : parameters)
        if (parameter->getId() == id)
            return parameter.get();
    return nullptr;
}

void ParameterSet::prepare(double sampleRate) noexcept
{
    for (auto& parameter : *this)
        parameter.prepare(sampleRate);
}

void ParameterSet::reset() noexcept
{
    for (auto& parameter : *this)
        parameter.reset();
}

void ParameterSet::resetToDefaults() noexcept
{
    for (auto& parameter : *this)
        parameter.resetToDefault();
}

juce::ValueTree ParameterSet::toValueTree() const
{
    juce::ValueTree tree(treeType);
    for (const auto& parameter : *this)
        tree.appendChild(
            juce::ValueTree(parameterType, {{idProperty, parameter.getId()}, {valueProperty, parameter.getValue()}}),
            nullptr);
    return tree;
}

juce::Result ParameterSet::fromValueTree(const juce::ValueTree& tree)
{
    if (!tree.hasType(treeType))
        return juce::Result::fail("The saved effect settings are missing or damaged.");

    // Missing ids keep their defaults, so start from a clean slate rather than from whatever was set before.
    resetToDefaults();

    for (const auto& child : tree)
    {
        if (!child.hasType(parameterType))
            continue;
        if (auto* parameter = find(child[idProperty].toString());
            parameter != nullptr && child.hasProperty(valueProperty))
            parameter->setValue(static_cast<float>(child[valueProperty]));
    }
    return juce::Result::ok();
}

} // namespace gedit::dsp
