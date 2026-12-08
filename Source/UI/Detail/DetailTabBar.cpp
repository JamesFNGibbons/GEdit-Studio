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

#include "UI/Detail/DetailTabBar.h"

#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr int tabRadioGroup = 4301;
} // namespace

DetailTabBar::DetailTabBar() = default;

int DetailTabBar::addTab(const juce::String& name, const juce::String& tooltip)
{
    const auto index = tabs.size();
    auto* tab = tabs.add(new juce::TextButton(name));
    tab->setClickingTogglesState(true);
    tab->setRadioGroupId(tabRadioGroup, juce::dontSendNotification);
    tab->setWantsKeyboardFocus(false);
    tab->setTooltip(tooltip);
    tab->setColour(juce::TextButton::buttonOnColourId, theme::accent);
    tab->setColour(juce::TextButton::textColourOnId, theme::textOnAccent);
    tab->setToggleState(index == current, juce::dontSendNotification);
    tab->onClick = [this, index]
    {
        if (!tabs[index]->getToggleState() || index == current)
            return;
        current = index;
        if (onTabChosen)
            onTabChosen(index);
    };
    addAndMakeVisible(tab);

    // Joined into one segmented control.
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) |
                                   (i < tabs.size() - 1 ? juce::Button::ConnectedOnRight : 0));
    resized();
    return index;
}

void DetailTabBar::setCurrentTab(int index)
{
    if (!juce::isPositiveAndBelow(index, tabs.size()))
        return;
    current = index;
    tabs[index]->setToggleState(true, juce::dontSendNotification);
}

void DetailTabBar::paint(juce::Graphics& g)
{
    g.fillAll(theme::panelRaised);
    g.setColour(theme::outline);
    g.fillRect(getLocalBounds().removeFromBottom(1));
}

void DetailTabBar::resized()
{
    auto area = getLocalBounds().reduced(4, 2).withTrimmedBottom(1);
    for (auto* tab : tabs)
        tab->setBounds(area.removeFromLeft(theme::detailTabWidth));
}

} // namespace gedit::ui
