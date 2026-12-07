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

#pragma once

#include "ChannelMeter.h"
#include "TrackMixControls.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** One track's channel strip in the mixer: a title bar in the track colour with the name
    (double-click to rename), a pan knob, the track activator and Solo, a vertical volume fader in
    dB with its value box, and beside the fader a dB scale and a stereo meter with clip lights and a
    peak readout (ChannelMeter).

    Reads and writes the track through model::Edit only, so it stays in sync with the track header.
    A fader or knob drag is one undo step. Click the title to select the track; right-click for the
    track menu. Message thread. */
class ChannelStrip : public juce::Component
{
public:
    ChannelStrip(model::Edit&, model::EditorState&);

    /** Show a track's values. Call on every edit or selection change. */
    void setTrack(const model::Track&, int index);
    const juce::Uuid& getTrackId() const noexcept { return mix.getTrackId(); }
    /** Pull the track's level from the engine. Call at the mixer's meter refresh rate. */
    void updateMeter(const engine::AudioEngine& engine);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;

    /** Fader range and law shared with the master strip and the meters (MeterScale::faderRange):
        -15 dB half-way up, 0 dB about five sixths of the way up. */
    static void styleFader(juce::Slider&);

private:
    model::Edit& edit;
    model::EditorState& editorState;

    TrackMixControls mix;
    juce::Label name;
    juce::Slider fader{juce::Slider::LinearVertical, juce::Slider::NoTextBox};
    juce::Slider panKnob{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};
    ChannelMeter meter{"Track output (post-fader, pre-master)"};
    juce::Colour colour;
    bool selected = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChannelStrip)
};

} // namespace gedit::ui
