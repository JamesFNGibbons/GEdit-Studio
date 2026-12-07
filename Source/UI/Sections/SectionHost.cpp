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

SectionHost::SectionHost()
{
    for (const auto& info : getAllSections())
    {
        auto panel = std::make_unique<ComingSoonPanel>(info.section);
        panel->onBackToStudio = [this]
        {
            if (onSectionRequested)
                onSectionRequested(Section::studio);
        };
        setPanel(info.section, std::unique_ptr<juce::Component>(std::move(panel)));
        placeholder[indexOf(info.section)] = true;
    }
    setSection(Section::studio);
}

SectionHost::~SectionHost()
{
    // Panels the host doesn't own may outlive it; take them out of the hierarchy first.
    removeAllChildren();
}

size_t SectionHost::indexOf(Section section) { return static_cast<size_t>(getSectionNumber(section) - 1); }

void SectionHost::install(Section section, juce::Component& panel)
{
    const auto i = indexOf(section);
    if (panels[i] != nullptr)
        removeChildComponent(panels[i]);
    panels[i] = &panel;
    placeholder[i] = false;
    addChildComponent(panel);
    panel.setVisible(section == current);
    if (section == current)
        panel.setBounds(getLocalBounds());
}

void SectionHost::setPanel(Section section, juce::Component& panel)
{
    install(section, panel);
    owned[indexOf(section)].reset(); // the placeholder (or a previous owned panel) is no longer needed
}

void SectionHost::setPanel(Section section, std::unique_ptr<juce::Component> panel)
{
    jassert(panel != nullptr);
    install(section, *panel);
    owned[indexOf(section)] = std::move(panel);
}

juce::Component& SectionHost::getPanel(Section section) const { return *panels[indexOf(section)]; }

bool SectionHost::hasPlaceholder(Section section) const { return placeholder[indexOf(section)]; }

void SectionHost::setSection(Section section)
{
    current = section;
    // Lay the panel out before showing it, so it never appears at a stale size.
    getPanel(section).setBounds(getLocalBounds());
    for (const auto& info : getAllSections())
        getPanel(info.section).setVisible(info.section == section);
}

void SectionHost::resized()
{
    // Only the visible panel is laid out; the others are when they're shown.
    getPanel(current).setBounds(getLocalBounds());
}

} // namespace gedit::ui
