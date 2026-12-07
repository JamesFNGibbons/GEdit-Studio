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

class ParameterSetTests : public juce::UnitTest
{
public:
    ParameterSetTests() : juce::UnitTest("ParameterSet", "GEdit") {}

    void runTest() override
    {
        beginTest("Parameters are found by id and iterated in order");
        {
            ParameterSet set;
            auto& gain = set.add("gain", "Gain", juce::NormalisableRange<float>(-60.0f, 24.0f), 0.0f,
                                 ParameterOptions{.unit = "dB"});
            auto& pan = set.add("pan", "Pan", juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f);

            expectEquals(set.size(), 2);
            expect(set.find("gain") == &gain);
            expect(set.find("pan") == &pan);
            expect(set.find("missing") == nullptr);
            expect(&set[1] == &pan);

            juce::StringArray ids;
            for (auto& parameter : set)
                ids.add(parameter.getId());
            expectEquals(ids.joinIntoString(","), juce::String("gain,pan"));
        }

        beginTest("ValueTree round-trip");
        {
            ParameterSet source;
            source.add("gain", "Gain", juce::NormalisableRange<float>(-60.0f, 24.0f), 0.0f).setValue(-7.5f);
            source.add("pan", "Pan", juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f).setValue(0.25f);

            const auto tree = source.toValueTree();
            expect(tree.hasType(ParameterSet::treeType));
            expectEquals(tree.getNumChildren(), 2);
            expectEquals(tree.getChild(0)["id"].toString(), juce::String("gain"));

            // Survive a trip through XML, as project files will.
            const auto reloaded = juce::ValueTree::fromXml(tree.toXmlString());

            ParameterSet destination;
            auto& gain = destination.add("gain", "Gain", juce::NormalisableRange<float>(-60.0f, 24.0f), 0.0f);
            auto& pan = destination.add("pan", "Pan", juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f);
            expect(destination.fromValueTree(reloaded).wasOk());
            expectWithinAbsoluteError(gain.getValue(), -7.5f, 1.0e-6f);
            expectWithinAbsoluteError(pan.getValue(), 0.25f, 1.0e-6f);
        }

        beginTest("Unknown ids are ignored and missing ids keep their defaults");
        {
            ParameterSet set;
            auto& gain = set.add("gain", "Gain", juce::NormalisableRange<float>(-60.0f, 24.0f), 0.0f);
            auto& pan = set.add("pan", "Pan", juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f);
            pan.setValue(0.9f);

            juce::ValueTree tree(ParameterSet::treeType);
            tree.appendChild(juce::ValueTree("Parameter", {{"id", "gain"}, {"value", 6.0}}), nullptr);
            tree.appendChild(juce::ValueTree("Parameter", {{"id", "removedInV2"}, {"value", 1.0}}), nullptr);
            tree.appendChild(juce::ValueTree("Parameter", {{"id", "gain-out-of-range"}, {"value", 99.0}}), nullptr);

            expect(set.fromValueTree(tree).wasOk());
            expectWithinAbsoluteError(gain.getValue(), 6.0f, 0.0f);
            expectWithinAbsoluteError(pan.getValue(), 0.0f, 0.0f);
        }

        beginTest("Saved values are clamped and a wrong tree is rejected");
        {
            ParameterSet set;
            auto& gain = set.add("gain", "Gain", juce::NormalisableRange<float>(-60.0f, 24.0f), 0.0f);
            gain.setValue(-3.0f);

            juce::ValueTree tree(ParameterSet::treeType);
            tree.appendChild(juce::ValueTree("Parameter", {{"id", "gain"}, {"value", 99.0}}), nullptr);
            expect(set.fromValueTree(tree).wasOk());
            expectWithinAbsoluteError(gain.getValue(), 24.0f, 0.0f);

            gain.setValue(-3.0f);
            expect(set.fromValueTree(juce::ValueTree("Something")).failed());
            expect(set.fromValueTree({}).failed());
            expectWithinAbsoluteError(gain.getValue(), -3.0f, 0.0f);
        }
    }
};

static ParameterSetTests parameterSetTests;

} // namespace gedit::dsp
