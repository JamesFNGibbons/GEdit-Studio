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

#include "UI/Sections/Section.h"
#include "UI/Sections/SectionSwitcher.h"

namespace gedit::ui
{

class SectionTests : public juce::UnitTest
{
public:
    SectionTests() : juce::UnitTest("Section", "GEdit") {}

    void runTest() override
    {
        beginTest("Sections are listed in switcher order, Studio first");
        {
            const auto& all = getAllSections();
            expect(all[0].section == Section::studio);
            for (int n = 1; n <= numSections; ++n)
            {
                const auto& info = all[static_cast<size_t>(n - 1)];
                expectEquals(getSectionNumber(info.section), n);
                expect(sectionFromNumber(n) == info.section);
                expect(&getSectionInfo(info.section) == &info);
            }
            expect(!sectionFromNumber(0).has_value());
            expect(!sectionFromNumber(numSections + 1).has_value());
        }

        beginTest("The settings ids are stable and round-trip");
        {
            const juce::StringArray expected{"studio", "stems", "restore", "master", "library", "export"};
            juce::StringArray ids;
            for (const auto& info : getAllSections())
            {
                ids.add(info.id);
                expect(sectionFromId(info.id) == info.section);
            }
            expect(ids == expected, "Saved section ids must never change");
        }

        beginTest("Unknown ids (e.g. from a newer version) give no section");
        {
            expect(!sectionFromId({}).has_value());
            expect(!sectionFromId("Studio").has_value());
            expect(!sectionFromId("dj").has_value());
        }

        beginTest("Every section has a name and a description");
        {
            for (const auto& info : getAllSections())
            {
                expect(juce::String(info.name).isNotEmpty());
                expect(juce::String(info.description).isNotEmpty());
            }
        }

        beginTest("Shortcuts are Cmd+Alt+1..6, one per section");
        {
            const auto cmdAlt = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
            for (const auto& info : getAllSections())
            {
                const auto key = SectionSwitcher::getShortcut(info.section);
                expectEquals(key.getKeyCode(), '0' + getSectionNumber(info.section));
                expectEquals(key.getModifiers().getRawFlags(), cmdAlt);
            }
        }
    }
};

static SectionTests sectionTests;

} // namespace gedit::ui
