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

#include "UI/Devices/DeviceView.h"

#include "UI/Theme.h"

namespace gedit::ui
{

DeviceView::DeviceView(model::Edit& edit, model::EditorState& es, engine::AudioEngine& engine)
    : editorState(es),
      chainView(edit, engine)
{
    browser.onAddRequested = [this](const juce::String& typeId) { chainView.addDevice(typeId); };
    browser.onCollapseToggled = [this] { resized(); };
    addAndMakeVisible(browser);
    addAndMakeVisible(chainView);

    editorState.addChangeListener(this);
    followSelection();
}

DeviceView::~DeviceView() { editorState.removeChangeListener(this); }

void DeviceView::changeListenerCallback(juce::ChangeBroadcaster*) { followSelection(); }

void DeviceView::followSelection()
{
    // Keep the chain on show when nothing is selected, like Ableton.
    if (const auto target = editorState.getDeviceTarget())
        chainView.setTarget(target);
}

void DeviceView::resized()
{
    auto area = getLocalBounds().withTrimmedTop(1); // the top edge line
    browser.setBounds(
        area.removeFromLeft(browser.isCollapsed() ? theme::deviceBrowserCollapsedWidth : theme::deviceBrowserWidth));
    area.removeFromLeft(1);
    chainView.setBounds(area);
}

void DeviceView::paint(juce::Graphics& g) { g.fillAll(theme::outline); }

} // namespace gedit::ui
