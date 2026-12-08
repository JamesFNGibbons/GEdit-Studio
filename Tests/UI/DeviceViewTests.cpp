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

#include "UI/Devices/DeviceBrowser.h"
#include "UI/Devices/DeviceCard.h"
#include "UI/Devices/ParameterControl.h"
#include "UI/Master/LoudnessWidgets.h"
#include "UI/Theme.h"

#include <limits>

namespace gedit::ui
{

class DeviceViewTests : public juce::UnitTest
{
public:
    DeviceViewTests() : juce::UnitTest("Device view", "GEdit") {}

    void runTest() override
    {
        beginTest("Parameters get a knob, a toggle or a choice from their range");
        {
            dsp::Parameter level("level", "Level", {-24.0f, 24.0f}, 0.0f, unit("dB"));
            expect(ParameterControl::kindOf(level) == ParameterControl::Kind::knob);

            dsp::Parameter onOff("on", "On", {0.0f, 1.0f, 1.0f}, 1.0f);
            expect(ParameterControl::kindOf(onOff) == ParameterControl::Kind::toggle);

            dsp::ParameterOptions named;
            named.valueToText = [](float v)
            { return juce::StringArray{"Low Shelf", "Bell", "High Shelf"}[juce::roundToInt(v)]; };
            dsp::Parameter shape("shape", "Shape", {0.0f, 2.0f, 1.0f}, 1.0f, named);
            expect(ParameterControl::kindOf(shape) == ParameterControl::Kind::choice);

            // Stepped but numeric (e.g. a band count): still a knob.
            dsp::Parameter count("count", "Count", {1.0f, 16.0f, 1.0f}, 4.0f);
            expect(ParameterControl::kindOf(count) == ParameterControl::Kind::knob);
        }

        beginTest("A parameter control shows and sets its parameter");
        {
            dsp::Parameter level("level", "Level", {-24.0f, 24.0f}, 0.0f, unit("dB"));
            ParameterControl control(level);
            int changes = 0;
            control.onChange = [&changes] { ++changes; };
            level.setValue(6.0f);
            control.refresh(); // shows the new value without reporting a change
            expectEquals(changes, 0);
            expect(control.getPreferredWidth() > 0 && control.getPreferredHeight() > 0);
        }

        beginTest("Device drags carry the type id, other drags don't");
        {
            const auto description = DeviceBrowser::dragDescriptionFor("gedit.gain");
            const auto typeId = DeviceBrowser::typeIdFromDrag(description);
            expect(typeId.has_value() && *typeId == "gedit.gain");
            expect(!DeviceBrowser::typeIdFromDrag(DeviceCard::dragDescriptionFor(juce::Uuid())).has_value());
            expect(!DeviceBrowser::typeIdFromDrag(juce::var()).has_value());
        }

        beginTest("A device card follows its slot, and an unknown device keeps a placeholder");
        {
            model::Edit edit;
            const auto master = model::ChainTarget::master();
            const auto gainId = edit.addDevice(master, "gedit.gain");
            const auto unknownId = edit.addDevice(master, "gedit.not-in-this-build");
            const auto* chain = edit.getChain(master);
            expect(chain != nullptr && chain->slots.size() == 2);

            DeviceCard gainCard(edit, master, *chain->find(gainId));
            expect(gainCard.getSlotId() == gainId);
            expect(gainCard.getPreferredWidth() >= theme::deviceCardMinWidth &&
                   gainCard.getPreferredWidth() <= theme::deviceCardMaxWidth);
            gainCard.setSize(gainCard.getPreferredWidth(), theme::deviceViewPreferredHeight);

            edit.setDeviceEnabled(master, gainId, false);
            gainCard.setSlot(*edit.getChain(master)->find(gainId)); // no throw, shows "off"

            DeviceCard unknownCard(edit, master, *edit.getChain(master)->find(unknownId));
            expectEquals(unknownCard.getPreferredWidth(), theme::deviceCardMinWidth);
            unknownCard.setSize(200, 200);
        }

        beginTest("Loudness values are formatted and coloured against the target");
        {
            expectEquals(loudness::formatLufs(-14.04f), juce::String::fromUTF8("\xe2\x88\x92") + "14.0");
            expectEquals(loudness::formatLufs(-100.0f), juce::String::fromUTF8("\xe2\x80\x94"));
            expect(!loudness::hasReading(-std::numeric_limits<float>::infinity()));
            expect(loudness::colourFor(-14.2f, -14.0f, false) == theme::loudnessOnTarget);
            expect(loudness::colourFor(-16.0f, -14.0f, false) == theme::loudnessNearTarget);
            expect(loudness::colourFor(-0.5f, -1.0f, true) == theme::loudnessOffTarget);
            expect(loudness::colourFor(-1.5f, -1.0f, true) == theme::loudnessOnTarget);
        }
    }

private:
    static dsp::ParameterOptions unit(const char* text)
    {
        dsp::ParameterOptions options;
        options.unit = text;
        return options;
    }
};

static DeviceViewTests deviceViewTests;

} // namespace gedit::ui
