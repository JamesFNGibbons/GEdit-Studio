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

#include "IO/Project/ProjectSerialiser.h"

namespace gedit::io
{

/** Device chains in project files: a round trip keeps every slot, and files without them still load. */
class DeviceChainSerialiserTests : public juce::UnitTest
{
public:
    DeviceChainSerialiserTests() : juce::UnitTest("Project files: device chains", "GEdit") {}

    static juce::ValueTree effectState(const juce::String& type, float value)
    {
        juce::ValueTree state("Effect", {{"type", type}, {"version", 2}});
        juce::ValueTree parameters("Parameters");
        parameters.appendChild(juce::ValueTree("Parameter", {{"id", "gain"}, {"value", value}}), nullptr);
        parameters.appendChild(juce::ValueTree("Parameter", {{"id", "mode"}, {"value", 2}}), nullptr);
        state.appendChild(parameters, nullptr);
        return state;
    }

    void runTest() override
    {
        const auto folder =
            juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("GEditDeviceChainSerialiserTests");
        const auto file = folder.getChildFile("Project.gedit");

        beginTest("Track and master chains round-trip through JSON");
        {
            model::Edit edit;
            edit.setSource(folder.getChildFile("a.wav"), 30.0);
            const auto trackId = edit.getTracks().front().id;
            edit.addDevice(model::ChainTarget::track(trackId), "gedit.gain", effectState("gedit.gain", -4.5f));
            const auto off = edit.addDevice(model::ChainTarget::track(trackId), "gedit.width");
            edit.setDeviceEnabled(model::ChainTarget::track(trackId), off, false);
            edit.addDevice(model::ChainTarget::master(), "gedit.eq", effectState("gedit.eq", 1.5f));
            edit.addDevice(model::ChainTarget::master(), "some.future.effect", effectState("some.future.effect", 0.0f));
            edit.setMasterChainBypassed(true);

            const auto saved = edit.getProjectState();
            // Through text, as on disk.
            const auto json = juce::JSON::parse(juce::JSON::toString(ProjectSerialiser::toJson(saved, file)));

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::fromJson(json, file, loaded, report).wasOk());
            expect(loaded.master == saved.master);
            expect(loaded.tracks.front().devices == saved.tracks.front().devices);
            expect(!loaded.tracks.front().devices.slots[1].enabled);
            expect(loaded.master.chainBypassed);
            expectEquals(loaded.master.devices.slots[1].typeId, juce::String("some.future.effect"));
        }

        beginTest("Projects saved before devices existed load with empty chains");
        {
            model::Edit edit;
            edit.setSource(folder.getChildFile("a.wav"), 30.0);
            auto json = ProjectSerialiser::toJson(edit.getProjectState(), file);
            json["master"].getDynamicObject()->removeProperty("devices");
            json["master"].getDynamicObject()->removeProperty("chainBypassed");
            if (auto* tracks = json["tracks"].getArray())
                for (auto& t : *tracks)
                    t.getDynamicObject()->removeProperty("devices");

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::fromJson(json, file, loaded, report).wasOk());
            expect(loaded.master.devices.isEmpty());
            expect(!loaded.master.chainBypassed);
            expect(loaded.tracks.front().devices.isEmpty());
        }

        beginTest("Damaged device entries are skipped, not fatal");
        {
            model::Edit edit;
            edit.setSource(folder.getChildFile("a.wav"), 30.0);
            auto json = ProjectSerialiser::toJson(edit.getProjectState(), file);
            juce::Array<juce::var> devices;
            devices.add(juce::var("not an object"));
            auto noType = juce::var(new juce::DynamicObject());
            noType.getDynamicObject()->setProperty("enabled", true);
            devices.add(noType);
            auto good = juce::var(new juce::DynamicObject());
            good.getDynamicObject()->setProperty("type", "gedit.gain");
            good.getDynamicObject()->setProperty("state", juce::var("garbage"));
            devices.add(good);
            json["master"].getDynamicObject()->setProperty("devices", devices);

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(ProjectSerialiser::fromJson(json, file, loaded, report).wasOk());
            expectEquals(static_cast<int>(loaded.master.devices.slots.size()), 1);
            expect(!loaded.master.devices.slots.front().state.isValid());
            expect(loaded.master.devices.slots.front().enabled);
        }
    }
};

static DeviceChainSerialiserTests deviceChainSerialiserTests;

} // namespace gedit::io
