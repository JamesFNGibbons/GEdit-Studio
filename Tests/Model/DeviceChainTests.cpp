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

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <vector>

namespace gedit::model
{

/** Device chains on tracks and the master: Edit's add/remove/move/enable/state/setChain, undo and gestures. */
class DeviceChainTests : public juce::UnitTest
{
public:
    DeviceChainTests() : juce::UnitTest("Device chains (model)", "GEdit") {}

    static void load(Edit& e)
    {
        e.setSource(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("a.wav"), 60.0);
    }

    static juce::ValueTree effectState(const juce::String& type, float gain)
    {
        juce::ValueTree state("Effect", {{"type", type}, {"version", 1}});
        juce::ValueTree parameters("Parameters");
        parameters.appendChild(juce::ValueTree("Parameter", {{"id", "gain"}, {"value", gain}}), nullptr);
        state.appendChild(parameters, nullptr);
        return state;
    }

    static std::vector<juce::String> typesOf(const EffectChainState& chain)
    {
        std::vector<juce::String> types;
        for (const auto& s : chain.slots)
            types.push_back(s.typeId);
        return types;
    }

    void runTest() override
    {
        beginTest("Devices are added, moved and removed on the master, each step undoable");
        {
            Edit e;
            load(e);
            const auto master = ChainTarget::master();
            expect(e.getChain(master) != nullptr && e.getChain(master)->isEmpty());

            const auto eq = e.addDevice(master, "gedit.eq");
            const auto limiter = e.addDevice(master, "gedit.limiter");
            const auto comp = e.addDevice(master, "gedit.compressor", {}, 1);
            expect(!eq.isNull() && !limiter.isNull() && !comp.isNull());
            expect(typesOf(*e.getChain(master)) ==
                   std::vector<juce::String>{"gedit.eq", "gedit.compressor", "gedit.limiter"});

            e.moveDevice(master, limiter, 0);
            expect(typesOf(*e.getChain(master)) ==
                   std::vector<juce::String>{"gedit.limiter", "gedit.eq", "gedit.compressor"});
            e.undo();
            expect(typesOf(*e.getChain(master)) ==
                   std::vector<juce::String>{"gedit.eq", "gedit.compressor", "gedit.limiter"});
            e.redo();
            expectEquals(*e.getChain(master)->indexOf(limiter), 0);

            e.removeDevice(master, eq);
            expectEquals(static_cast<int>(e.getChain(master)->slots.size()), 2);
            e.undo();
            expect(e.getChain(master)->find(eq) != nullptr);
        }

        beginTest("Track chains are separate from the master's and unknown tracks are ignored");
        {
            Edit e;
            load(e);
            const auto trackId = e.getTracks().front().id;
            const auto slot = e.addDevice(ChainTarget::track(trackId), "gedit.gain");
            expect(!slot.isNull());
            expectEquals(static_cast<int>(e.getTracks().front().devices.slots.size()), 1);
            expect(e.getMaster().devices.isEmpty());

            expect(e.addDevice(ChainTarget::track(juce::Uuid()), "gedit.gain").isNull());
            expect(e.getChain(ChainTarget::track(juce::Uuid())) == nullptr);

            e.setDeviceEnabled(ChainTarget::track(trackId), slot, false);
            expect(!e.getTracks().front().devices.slots.front().enabled);
            e.undo();
            expect(e.getTracks().front().devices.slots.front().enabled);
        }

        beginTest("A knob drag in a gesture is one undo step, and equal settings change nothing");
        {
            Edit e;
            load(e);
            const auto master = ChainTarget::master();
            const auto slot = e.addDevice(master, "gedit.gain", effectState("gedit.gain", 0.0f));
            auto& undo = e.getUndoManager();

            e.beginGesture("Change Device");
            for (int i = 1; i <= 10; ++i)
                e.setDeviceState(master, slot, effectState("gedit.gain", static_cast<float>(-i)));
            e.endGesture();
            expect(e.getChain(master)->find(slot)->state.isEquivalentTo(effectState("gedit.gain", -10.0f)));

            e.undo(); // the whole drag
            expect(e.getChain(master)->find(slot)->state.isEquivalentTo(effectState("gedit.gain", 0.0f)));
            e.redo();
            expect(e.getChain(master)->find(slot)->state.isEquivalentTo(effectState("gedit.gain", -10.0f)));

            // The same values again (a different tree with equal content) aren't a change.
            const auto stateBefore = e.getProjectState();
            const auto canUndoBefore = undo.getUndoDescription();
            e.setDeviceState(master, slot, effectState("gedit.gain", -10.0f));
            expect(e.getProjectState() == stateBefore);
            expectEquals(undo.getUndoDescription(), canUndoBefore);
        }

        beginTest("The edit keeps its own copy of a device's state");
        {
            Edit e;
            load(e);
            auto state = effectState("gedit.gain", -3.0f);
            const auto slot = e.addDevice(ChainTarget::master(), "gedit.gain", state);
            state.getChild(0).getChild(0).setProperty("value", 6.0f, nullptr); // the caller changes its tree
            expect(
                e.getChain(ChainTarget::master())->find(slot)->state.isEquivalentTo(effectState("gedit.gain", -3.0f)));
        }

        beginTest("setChain replaces a whole chain as one step and fills in missing ids");
        {
            Edit e;
            load(e);
            e.addDevice(ChainTarget::master(), "gedit.gain");

            EffectChainState suggestion;
            for (const auto* type : {"gedit.eq", "gedit.compressor", "gedit.limiter"})
            {
                EffectSlot s;
                s.id = juce::Uuid::null();
                s.typeId = type;
                suggestion.slots.push_back(s);
            }
            e.setChain(ChainTarget::master(), suggestion, "Apply Mastering");
            const auto& chain = *e.getChain(ChainTarget::master());
            expect(typesOf(chain) == std::vector<juce::String>{"gedit.eq", "gedit.compressor", "gedit.limiter"});
            for (const auto& s : chain.slots)
                expect(!s.id.isNull());
            expectEquals(e.getUndoManager().getUndoDescription(), juce::String("Apply Mastering"));
            e.undo();
            expect(typesOf(*e.getChain(ChainTarget::master())) == std::vector<juce::String>{"gedit.gain"});
        }

        beginTest("The master A/B switch is undoable and part of the project state");
        {
            Edit e;
            load(e);
            expect(!e.getMaster().chainBypassed);
            e.setMasterChainBypassed(true);
            expect(e.getMaster().chainBypassed);
            e.undo();
            expect(!e.getMaster().chainBypassed);
        }

        beginTest("The device view follows the selected track or the master");
        {
            EditorState state;
            expect(!state.getDeviceTarget().has_value());
            const juce::Uuid track;
            state.selectTrack(track);
            expect(state.getDeviceTarget() == ChainTarget::track(track));
            state.selectMaster();
            expect(state.getDeviceTarget() == ChainTarget::master());
            state.selectTrack(track); // already selected: clicking it again still leaves the master
            expect(state.getDeviceTarget() == ChainTarget::track(track));
        }
    }
};

static DeviceChainTests deviceChainTests;

} // namespace gedit::model
