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

#include "UI/Master/MasteringControls.h"

#include "DSP/Mastering/CompressorEffect.h"
#include "DSP/Mastering/LimiterEffect.h"
#include "DSP/Mastering/MultibandCompressorEffect.h"
#include "DSP/Mastering/ParametricEqEffect.h"
#include "DSP/Mastering/SaturationEffect.h"
#include "DSP/Mastering/StereoWidthEffect.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "UI/Devices/ParameterControl.h"
#include "UI/Master/MasterKnob.h"

#include <memory>

namespace gedit::ui
{

class MasteringControlsTests : public juce::UnitTest
{
public:
    MasteringControlsTests() : juce::UnitTest("Mastering controls", "GEdit") {}

    void runTest() override
    {
        namespace m = engine::mastering;

        beginTest("The devices come in mastering order");
        {
            const auto& order = MasteringControls::deviceOrder();
            expectEquals(static_cast<int>(order.size()), 6);
            expectEquals(order[0], juce::String(m::eqId));
            expectEquals(order[1], juce::String(m::compressorId));
            expectEquals(order[2], juce::String(m::multibandId));
            expectEquals(order[3], juce::String(m::widthId));
            expectEquals(order[4], juce::String(m::saturationId));
            expectEquals(order[5], juce::String(m::limiterId));
        }

        beginTest("Every control maps to a real parameter of its device, shown the right way");
        {
            for (const auto& typeId : MasteringControls::deviceOrder())
            {
                const auto effect = makeEffect(typeId);
                expect(effect != nullptr, typeId);
                if (effect == nullptr)
                    continue;
                const auto specs = MasteringControls::controlsFor(typeId);
                expect(!specs.empty(), typeId);
                for (const auto& spec : specs)
                {
                    const auto* parameter = effect->parameters().find(spec.parameterId);
                    expect(parameter != nullptr, typeId + ": " + spec.parameterId);
                    if (parameter == nullptr)
                        continue;
                    const auto kind = ParameterControl::kindOf(*parameter);
                    switch (spec.kind)
                    {
                        case MasteringControls::ControlKind::knob:
                            expect(kind == ParameterControl::Kind::knob, spec.parameterId);
                            break;
                        case MasteringControls::ControlKind::toggle:
                            expect(kind == ParameterControl::Kind::toggle, spec.parameterId);
                            break;
                        case MasteringControls::ControlKind::choice:
                            expect(kind == ParameterControl::Kind::choice, spec.parameterId);
                            break;
                    }
                    expect(spec.group >= 0 && spec.group <= 3);
                }
            }
            expect(MasteringControls::controlsFor("gedit.unknown").empty());
        }

        beginTest("Each device's knobs are the ones asked for");
        {
            expectIds(m::eqId, {"output"});
            expectIds(m::compressorId,
                      {"threshold", "ratio", "attack", "release", "makeup", "mix", "knee", "auto_release"});
            expectIds(m::widthId, {"width", "bass_mono", "balance"});
            expectIds(m::saturationId, {"type", "drive", "mix", "output"});
            expectIds(m::limiterId, {"gain", "ceiling", "release", "auto_release"});

            // The multiband: crossovers in the main area, then Low / Mid / High columns.
            const auto specs = MasteringControls::controlsFor(m::multibandId);
            int perBand[4] = {0, 0, 0, 0};
            for (const auto& spec : specs)
            {
                ++perBand[spec.group];
                if (spec.group > 0)
                {
                    const juce::String prefix = spec.group == 1 ? "low_" : spec.group == 2 ? "mid_" : "high_";
                    expect(juce::String(spec.parameterId).startsWith(prefix), spec.parameterId);
                }
            }
            expectEquals(juce::String(specs[0].parameterId), juce::String("xover_low"));
            expectEquals(juce::String(specs[1].parameterId), juce::String("xover_high"));
            expectEquals(perBand[1], 5);
            expectEquals(perBand[2], 5);
            expectEquals(perBand[3], 5);
        }

        beginTest("A missing device is inserted in mastering order");
        {
            const auto chainOf = [](std::initializer_list<const char*> types)
            {
                model::EffectChainState chain;
                for (const auto* type : types)
                    chain.slots.push_back({juce::Uuid(), type, true, {}});
                return chain;
            };
            expectEquals(MasteringControls::insertIndexFor(chainOf({}), m::limiterId), 0);
            expectEquals(MasteringControls::insertIndexFor(chainOf({m::eqId, m::limiterId}), m::compressorId), 1);
            expectEquals(MasteringControls::insertIndexFor(chainOf({m::compressorId}), m::eqId), 0);
            expectEquals(
                MasteringControls::insertIndexFor(chainOf({m::eqId, m::compressorId, m::widthId}), m::limiterId), 3);
            expectEquals(
                MasteringControls::insertIndexFor(chainOf({m::eqId, m::saturationId, m::limiterId}), m::multibandId),
                1);
            // Other devices don't hold the order back.
            expectEquals(MasteringControls::insertIndexFor(chainOf({m::gainId, m::limiterId}), m::widthId), 1);
            expectEquals(MasteringControls::insertIndexFor(chainOf({m::eqId}), "gedit.unknown"), 1);
        }

        beginTest("A knob drag moves through the range, finer with Shift");
        {
            expectWithinAbsoluteError(MasterKnob::positionAfterDrag(0.5f, 100.0f, false), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(MasterKnob::positionAfterDrag(0.5f, 100.0f, true), 0.6f, 1.0e-6f);
            expectWithinAbsoluteError(MasterKnob::positionAfterDrag(0.5f, -50.0f, false), 0.25f, 1.0e-6f);
            expectEquals(MasterKnob::positionAfterDrag(0.1f, -1000.0f, false), 0.0f);

            dsp::Parameter level("level", "Level", {-24.0f, 24.0f}, 0.0f);
            MasterKnob knob(level, "Level");
            int changes = 0;
            knob.onChange = [&changes] { ++changes; };
            level.setValue(6.0f);
            knob.refresh(); // shows the value without reporting a change
            expectEquals(changes, 0);
            expectEquals(knob.getLabel(), juce::String("Level"));
        }
    }

private:
    static std::unique_ptr<dsp::Effect> makeEffect(const juce::String& typeId)
    {
        namespace m = engine::mastering;
        if (typeId == m::eqId)
            return std::make_unique<dsp::ParametricEqEffect>();
        if (typeId == m::compressorId)
            return std::make_unique<dsp::CompressorEffect>();
        if (typeId == m::multibandId)
            return std::make_unique<dsp::MultibandCompressorEffect>();
        if (typeId == m::widthId)
            return std::make_unique<dsp::StereoWidthEffect>();
        if (typeId == m::saturationId)
            return std::make_unique<dsp::SaturationEffect>();
        if (typeId == m::limiterId)
            return std::make_unique<dsp::LimiterEffect>();
        return nullptr;
    }

    void expectIds(const char* typeId, std::initializer_list<const char*> ids)
    {
        const auto specs = MasteringControls::controlsFor(typeId);
        expectEquals(static_cast<int>(specs.size()), static_cast<int>(ids.size()), typeId);
        size_t i = 0;
        for (const auto* id : ids)
        {
            if (i < specs.size())
                expectEquals(juce::String(specs[i].parameterId), juce::String(id));
            ++i;
        }
    }
};

static MasteringControlsTests masteringControlsTests;

} // namespace gedit::ui
