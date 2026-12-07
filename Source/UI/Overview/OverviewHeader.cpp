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

#include "UI/Overview/OverviewHeader.h"

#include "UI/Theme.h"

namespace gedit::ui
{

OverviewHeader::OverviewHeader() : wholeButton("Whole", theme::accent), followButton("Follow", theme::accent)
{
    wholeButton.setTooltip("Show the whole mix in the overview, with a box for the part the arrangement shows");
    followButton.setTooltip("Show the same bars as the arrangement in the overview, at the same zoom");
    wholeButton.onClick = [this]
    {
        if (onModeChosen)
            onModeChosen(false);
    };
    followButton.onClick = [this]
    {
        if (onModeChosen)
            onModeChosen(true);
    };
    addAndMakeVisible(wholeButton);
    addAndMakeVisible(followButton);
}

void OverviewHeader::setFollowsView(bool follow)
{
    wholeButton.setToggleState(!follow, juce::dontSendNotification);
    followButton.setToggleState(follow, juce::dontSendNotification);
}

void OverviewHeader::paint(juce::Graphics& g)
{
    g.fillAll(theme::panel);
    g.setColour(theme::text);
    g.setFont(theme::font(12.0f, true));
    g.drawText("Mix", getLocalBounds().reduced(theme::overviewHeaderPadding).removeFromTop(theme::overviewHeaderRow),
               juce::Justification::centredLeft, true);
}

void OverviewHeader::resized()
{
    auto r = getLocalBounds().reduced(theme::overviewHeaderPadding);
    r.removeFromTop(theme::overviewHeaderRow + theme::overviewHeaderPadding);
    auto row = r.removeFromTop(theme::overviewHeaderRow);
    const auto half = (row.getWidth() - theme::overviewHeaderPadding) / 2;
    wholeButton.setBounds(row.removeFromLeft(half));
    row.removeFromLeft(theme::overviewHeaderPadding);
    followButton.setBounds(row);
}

} // namespace gedit::ui
