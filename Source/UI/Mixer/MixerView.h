/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "ChannelStrip.h"

#include "ChannelMeter.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** The mixer (Ableton's Mixer view, docked at the bottom in place of the clip detail view): one
    ChannelStrip per track, scrolling sideways when they don't fit, and a master strip with the
    master volume and output meter on the right.

    Follows the edit (strips are added, removed, reordered and refreshed on every change, including
    undo) and the track selection. Meters refresh at 60 Hz only while the mixer is showing.
    Message thread. */
class MixerView : public juce::Component,
                  private model::Edit::Listener,
                  private juce::ChangeListener,
                  private juce::Timer
{
public:
    MixerView(model::Edit&, model::EditorState&, engine::AudioEngine&);
    ~MixerView() override;

    /** Height the strips are designed for. */
    static constexpr int preferredHeight = 250;
    /** Below this height the faders get too short to use. */
    static constexpr int minimumHeight = 190;

    /** The master strip was clicked: the owner shows the master's devices. */
    std::function<void()> onMasterClicked;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

private:
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void updateStrips();
    void updateTimer();

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;

    juce::Viewport viewport;
    juce::Component stripHolder;
    std::vector<std::unique_ptr<ChannelStrip>> strips; ///< one per track, in track order

    /** Master volume (fader and value box) and the output meter. */
    class MasterStrip;
    std::unique_ptr<MasterStrip> master;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerView)
};

} // namespace gedit::ui
