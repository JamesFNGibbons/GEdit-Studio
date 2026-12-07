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
/** Version 2 of a test effect whose single parameter was called "amount" in version 1. */
class RecordingEffect final : public Effect
{
public:
    RecordingEffect() : level(parameters().add("level", "Level", juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f)) {}

    static const EffectDescriptor& descriptor()
    {
        static const EffectDescriptor instance{"test.recording", "Recording", "Test", 2};
        return instance;
    }

    const EffectDescriptor& getDescriptor() const override { return descriptor(); }
    void process(const juce::dsp::ProcessContextReplacing<float>&) noexcept override {}

    Parameter& level;
    int prepareCalls = 0, resetCalls = 0;
    juce::uint32 preparedBlockSize = 0;

protected:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override
    {
        ++prepareCalls;
        preparedBlockSize = spec.maximumBlockSize;
    }

    void resetEffect() override { ++resetCalls; }

    juce::ValueTree migrateParameters(juce::ValueTree savedParameters, int savedVersion) const override
    {
        if (savedVersion < 2)
            for (auto child : savedParameters)
                if (child["id"].toString() == "amount")
                    child.setProperty("id", "level", nullptr);
        return savedParameters;
    }
};
} // namespace

class EffectTests : public juce::UnitTest
{
public:
    EffectTests() : juce::UnitTest("Effect", "GEdit") {}

    void runTest() override
    {
        beginTest("prepare stores the spec, prepares parameters and calls prepareEffect");
        {
            RecordingEffect effect;
            effect.prepare({44100.0, 256, 2});
            expectEquals(effect.prepareCalls, 1);
            expectEquals(static_cast<int>(effect.preparedBlockSize), 256);
            expectEquals(static_cast<int>(effect.getProcessSpec().numChannels), 2);
            expectEquals(effect.getLatencySamples(), 0);
            expectWithinAbsoluteError(effect.getTailSeconds(), 0.0, 0.0);

            effect.level.setValue(1.0f);
            effect.level.updateTarget();
            expect(effect.level.isSmoothing());
            effect.reset();
            expectEquals(effect.resetCalls, 1);
            expect(!effect.level.isSmoothing());
        }

        beginTest("State round-trip");
        {
            RecordingEffect source;
            source.level.setValue(0.8f);
            const auto state = source.getState();
            expect(state.hasType(Effect::stateType));
            expectEquals(Effect::getTypeId(state), juce::String("test.recording"));
            expectEquals(static_cast<int>(state["version"]), 2);

            RecordingEffect destination;
            expect(destination.setState(state).wasOk());
            expectWithinAbsoluteError(destination.level.getValue(), 0.8f, 1.0e-6f);
        }

        beginTest("Older state is migrated; newer, foreign or damaged state is rejected");
        {
            juce::ValueTree parameters("Parameters");
            parameters.appendChild(juce::ValueTree("Parameter", {{"id", "amount"}, {"value", 0.1}}), nullptr);
            juce::ValueTree oldState(Effect::stateType, {{"type", "test.recording"}, {"version", 1}});
            oldState.appendChild(parameters, nullptr);

            RecordingEffect effect;
            expect(effect.setState(oldState).wasOk());
            expectWithinAbsoluteError(effect.level.getValue(), 0.1f, 1.0e-6f);
            expectEquals(oldState.getChild(0).getChild(0)["id"].toString(), juce::String("amount"),
                         "migration must not modify the caller's tree");

            auto newer = oldState.createCopy();
            newer.setProperty("version", 3, nullptr);
            expect(effect.setState(newer).failed());

            auto foreign = oldState.createCopy();
            foreign.setProperty("type", "gedit.other", nullptr);
            expect(effect.setState(foreign).failed());

            expect(effect.setState(juce::ValueTree("Nope")).failed());
            expectWithinAbsoluteError(effect.level.getValue(), 0.1f, 1.0e-6f);
        }
    }
};

static EffectTests effectTests;

} // namespace gedit::dsp
