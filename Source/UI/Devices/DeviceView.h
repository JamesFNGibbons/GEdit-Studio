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

#pragma once

#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Devices/DeviceBrowser.h"
#include "UI/Devices/DeviceChainView.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** The Studio's bottom panel in device mode, like Ableton's Device View: the device browser on the
    left (collapsible) and the chain of the track last clicked, or of the master after clicking the
    master strip. Clicking a clip or empty space keeps the chain on show. Message thread. */
class DeviceView : public juce::Component, private juce::ChangeListener
{
public:
    DeviceView(model::Edit& edit, model::EditorState& editorState, engine::AudioEngine& engine);
    ~DeviceView() override;

    /** The chain on show (nullopt: none yet). */
    std::optional<model::ChainTarget> getTarget() const { return chainView.getTarget(); }

    void resized() override;
    void paint(juce::Graphics&) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void followSelection();

    model::EditorState& editorState;
    DeviceBrowser browser;
    DeviceChainView chainView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeviceView)
};

} // namespace gedit::ui
