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

#include "DSP/Framework/Effect.h"

namespace gedit::dsp
{

namespace
{
const juce::Identifier typeProperty{"type"};
const juce::Identifier versionProperty{"version"};
} // namespace

const juce::Identifier Effect::stateType{"Effect"};

juce::String Effect::getTypeId(const juce::ValueTree& state)
{
    return state.hasType(stateType) ? state[typeProperty].toString() : juce::String();
}

void Effect::prepare(const juce::dsp::ProcessSpec& spec)
{
    jassert(spec.sampleRate > 0.0 && spec.maximumBlockSize > 0);
    processSpec = spec;
    parameterSet.prepare(spec.sampleRate);
    prepareEffect(spec);
}

void Effect::reset()
{
    parameterSet.reset();
    resetEffect();
}

juce::ValueTree Effect::getState() const
{
    const auto& descriptor = getDescriptor();
    juce::ValueTree state(stateType, {{typeProperty, descriptor.id}, {versionProperty, descriptor.version}});
    state.appendChild(parameterSet.toValueTree(), nullptr);
    return state;
}

juce::Result Effect::setState(const juce::ValueTree& state)
{
    const auto& descriptor = getDescriptor();

    if (!state.hasType(stateType))
        return juce::Result::fail("The saved effect settings are missing or damaged.");

    if (state[typeProperty].toString() != descriptor.id)
        return juce::Result::fail("The saved settings belong to a different effect (\"" +
                                  state[typeProperty].toString() + "\"), not " + descriptor.name + ".");

    const int savedVersion = state.getProperty(versionProperty, descriptor.version);
    if (savedVersion > descriptor.version)
        return juce::Result::fail(descriptor.name +
                                  " settings were saved by a newer version of GEdit Studio. Please update to load "
                                  "them.");

    auto savedParameters = state.getChildWithName(ParameterSet::treeType);
    if (savedVersion < descriptor.version)
        savedParameters = migrateParameters(savedParameters.createCopy(), savedVersion);

    return parameterSet.fromValueTree(savedParameters);
}

} // namespace gedit::dsp
