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

#include "UI/Settings/SettingsPage.h"

#include "UI/Theme.h"

namespace gedit::ui
{

SettingsPage::SettingsPage(SettingsPageInfo pageInfo) : info(std::move(pageInfo)) { setName(info.title); }

SettingsPage::~SettingsPage() = default;

int SettingsPage::getContentHeight(int /*width*/) const { return 0; }

void SettingsPage::pageShown() {}

void SettingsPage::contentHeightChanged()
{
    if (onContentHeightChanged)
        onContentHeightChanged();
}

void SettingsPage::drawHint(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area)
{
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::settingsHintHeight));
    g.drawFittedText(text, area, juce::Justification::topLeft, 2);
}

} // namespace gedit::ui
