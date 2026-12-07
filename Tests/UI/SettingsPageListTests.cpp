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

#include "UI/Settings/SettingsPageList.h"

namespace gedit::ui
{

class SettingsPageListTests : public juce::UnitTest
{
public:
    SettingsPageListTests() : juce::UnitTest("SettingsPageList", "GEdit") {}

    void runTest() override
    {
        beginTest("Pages keep the order they were added in; ids must be new and not empty");
        {
            SettingsPageList list;
            expect(list.isEmpty());
            expect(list.add({"general", "General", "sliders"}));
            expect(list.add({"audio", "Audio", "speaker"}));
            expect(!list.add({"audio", "Audio again", {}}));
            expect(!list.add({{}, "No id", {}}));

            expectEquals(list.size(), 2);
            expectEquals(list[0].id, juce::String("general"));
            expectEquals(list[1].title, juce::String("Audio"));
            expect(list.indexOf("audio") == std::optional<int>(1));
            expect(!list.indexOf("models").has_value());
        }

        beginTest("Resolving a request: the page asked for, else the current one, else the first");
        {
            SettingsPageList list;
            expectEquals(list.resolve("audio", 0), -1);

            list.add({"general", "General", {}});
            list.add({"audio", "Audio", {}});
            list.add({"models", "Models", {}});

            expectEquals(list.resolve("models", 0), 2);
            expectEquals(list.resolve({}, 1), 1);        // no request: stay where we are
            expectEquals(list.resolve("unknown", 1), 1); // e.g. a page from a newer version
            expectEquals(list.resolve({}, -1), 0);       // first time: the first page
            expectEquals(list.resolve("unknown", 7), 0); // stale index
        }
    }
};

static SettingsPageListTests settingsPageListTests;

} // namespace gedit::ui
