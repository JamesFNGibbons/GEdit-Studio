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

#include "UI/Sections/SectionHost.h"

#include "UI/Sections/ComingSoonPanel.h"

namespace gedit::ui
{

class SectionHostTests : public juce::UnitTest
{
public:
    SectionHostTests() : juce::UnitTest("SectionHost", "GEdit") {}

    void runTest() override
    {
        beginTest("Every section starts with a placeholder; Studio is shown");
        {
            SectionHost host;
            expect(host.getSection() == Section::studio);
            for (const auto& info : getAllSections())
            {
                expect(host.hasPlaceholder(info.section));
                auto* panel = dynamic_cast<ComingSoonPanel*>(&host.getPanel(info.section));
                expect(panel != nullptr && panel->getSection() == info.section);
            }
            expectEquals(visibleCount(host), 1);
            expect(host.getPanel(Section::studio).isVisible());
        }

        beginTest("Switching shows exactly the chosen panel, laid out to fill the host");
        {
            SectionHost host;
            host.setSize(400, 300);
            host.setSection(Section::master);
            expect(host.getSection() == Section::master);
            expectEquals(visibleCount(host), 1);
            expect(host.getPanel(Section::master).isVisible());
            expect(host.getPanel(Section::master).getBounds() == host.getLocalBounds());

            host.setSize(500, 320);
            expect(host.getPanel(Section::master).getBounds() == host.getLocalBounds());
        }

        beginTest("A real panel replaces the placeholder and keeps its state while hidden");
        {
            juce::Component studio;
            {
                SectionHost host;
                host.setSize(400, 300);
                host.setPanel(Section::studio, studio);
                expect(!host.hasPlaceholder(Section::studio));
                expect(&host.getPanel(Section::studio) == &studio);
                expect(studio.isVisible());
                expect(studio.getParentComponent() == &host);

                host.setSection(Section::stems);
                expect(!studio.isVisible());
                expect(studio.getParentComponent() == &host); // hidden, not removed

                host.setSize(600, 400); // resized while hidden
                host.setSection(Section::studio);
                expect(studio.isVisible());
                expect(studio.getBounds() == host.getLocalBounds());
            }
            expect(studio.getParentComponent() == nullptr); // an unowned panel outlives the host
        }

        beginTest("An owned panel can replace a placeholder (as the Stems panel will)");
        {
            SectionHost host;
            auto stems = std::make_unique<juce::Component>();
            auto* raw = stems.get();
            host.setPanel(Section::stems, std::move(stems));
            expect(&host.getPanel(Section::stems) == raw);
            expect(!host.hasPlaceholder(Section::stems));
            expect(!raw->isVisible());
            host.setSection(Section::stems);
            expect(raw->isVisible());
        }

        beginTest("A placeholder's Back to Studio button asks the owner for Studio");
        {
            SectionHost host;
            std::optional<Section> requested;
            host.onSectionRequested = [&](Section s) { requested = s; };
            host.setSection(Section::restore);
            auto* panel = dynamic_cast<ComingSoonPanel*>(&host.getPanel(Section::restore));
            expect(panel != nullptr);
            if (panel != nullptr && panel->onBackToStudio)
                panel->onBackToStudio();
            expect(requested == Section::studio);
            expect(host.getSection() == Section::restore); // the owner decides
        }
    }

private:
    static int visibleCount(const SectionHost& host)
    {
        int n = 0;
        for (const auto& info : getAllSections())
            n += host.getPanel(info.section).isVisible() ? 1 : 0;
        return n;
    }
};

static SectionHostTests sectionHostTests;

} // namespace gedit::ui
