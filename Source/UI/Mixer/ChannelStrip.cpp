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

#include "ChannelStrip.h"

#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr int titleHeight = theme::clipTitleHeight + 3;
constexpr int knobSize = 34;
constexpr int rowHeight = 18;
} // namespace

void ChannelStrip::styleFader(juce::Slider& s)
{
    s.setNormalisableRange(MeterScale::faderRange());
    s.setDoubleClickReturnValue(true, 0.0);
    s.setColour(juce::Slider::trackColourId, theme::accent);
    s.setColour(juce::Slider::backgroundColourId, theme::background);
    s.setColour(juce::Slider::thumbColourId, theme::text);
}

ChannelStrip::ChannelStrip(model::Edit& e, model::EditorState& s) : edit(e), editorState(s), mix(e)
{
    setOpaque(true);
    mix.addTo(*this, false, false); // the strip has its own meter, with a scale
    addAndMakeVisible(meter);
    mix.activator.setTooltip("Track activator: click to mute or unmute the track");

    name.setFont(theme::font(12.0f, true));
    name.setEditable(false, true, false);
    name.setJustificationType(juce::Justification::centred);
    name.setTooltip("Track name: double-click to rename, click to select the track, right-click for more");
    name.setColour(juce::Label::textColourId, theme::textOnAccent);
    name.setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    name.setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    name.onTextChange = [this]
    {
        const auto text = name.getText().trim();
        if (text.isNotEmpty())
            edit.setTrackName(mix.getTrackId(), text);
        else if (const auto* t = edit.findTrack(mix.getTrackId()))
            name.setText(t->name, juce::dontSendNotification);
    };
    name.addMouseListener(this, false);
    addAndMakeVisible(name);

    styleFader(fader);
    fader.setTooltip("Track volume: drag to change, double-click for 0 dB");
    fader.onValueChange = [this] { edit.setTrackVolume(mix.getTrackId(), static_cast<float>(fader.getValue())); };
    fader.onDragStart = [this] { edit.beginGesture("Track Volume"); };
    fader.onDragEnd = [this] { edit.endGesture(); };
    addAndMakeVisible(fader);

    panKnob.setRange(-1.0, 1.0, 0.01);
    panKnob.setDoubleClickReturnValue(true, 0.0);
    panKnob.setColour(juce::Slider::rotarySliderFillColourId, theme::accent);
    // Darker than both the strip and its selected fill, so the knob's track shows on either.
    panKnob.setColour(juce::Slider::rotarySliderOutlineColourId, theme::background);
    panKnob.setTooltip("Track pan: drag to change, double-click to centre");
    panKnob.onValueChange = [this] { edit.setTrackPan(mix.getTrackId(), static_cast<float>(panKnob.getValue())); };
    panKnob.onDragStart = [this] { edit.beginGesture("Track Pan"); };
    panKnob.onDragEnd = [this] { edit.endGesture(); };
    addAndMakeVisible(panKnob);
}

void ChannelStrip::setTrack(const model::Track& track, int index)
{
    mix.setTrack(track, index);
    if (!name.isBeingEdited())
        name.setText(track.name, juce::dontSendNotification);
    fader.setValue(static_cast<double>(track.mix.volumeDb), juce::dontSendNotification);
    panKnob.setValue(static_cast<double>(track.mix.pan), juce::dontSendNotification);

    colour = track.colour;
    selected = editorState.isTrackSelected(track.id);
    repaint(); // title colour, selection and the pan readout
}

void ChannelStrip::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.fillAll(selected ? theme::control : theme::panelRaised);

    g.setColour(theme::outline);
    g.fillRect(r.removeFromRight(1));

    g.setColour(selected ? colour.brighter(0.25f) : colour);
    g.fillRect(r.removeFromTop(titleHeight));

    // Pan readout under the knob.
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.0f));
    g.drawText(TrackMixControls::formatPan(panKnob.getValue()),
               panKnob.getBounds().translated(0, panKnob.getHeight() - 4).withHeight(12), juce::Justification::centred,
               false);
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().withTrimmedRight(1);
    name.setBounds(r.removeFromTop(titleHeight).reduced(2, 0));
    r.reduce(5, 4);

    panKnob.setBounds(r.removeFromTop(knobSize).withSizeKeepingCentre(knobSize, knobSize));
    r.removeFromTop(10); // pan readout

    auto buttons = r.removeFromTop(rowHeight);
    const auto half = (buttons.getWidth() - 2) / 2;
    mix.activator.setBounds(buttons.removeFromLeft(half));
    mix.solo.setBounds(buttons.removeFromRight(half));
    r.removeFromTop(6);

    mix.volume.setBounds(r.removeFromBottom(rowHeight));
    r.removeFromBottom(4);

    ChannelMeter::layoutBesideFader(r, fader, meter);
}

void ChannelStrip::updateMeter(const engine::AudioEngine& engine)
{
    // Linear sample peaks of the track after its volume and pan, before the master volume.
    const auto& id = mix.getTrackId();
    meter.setLevels(engine.getTrackLevel(id, 0), engine.getTrackLevel(id, 1));
}

void ChannelStrip::mouseDown(const juce::MouseEvent& event)
{
    const auto& id = mix.getTrackId();
    if (event.mods.isPopupMenu())
    {
        juce::Component::SafePointer<ChannelStrip> safe(this);
        showTrackMenu(edit, editorState, id, *this,
                      [safe]
                      {
                          if (safe != nullptr)
                              safe->name.showEditor();
                      });
        return;
    }

    editorState.selectTrack(id);
    editorState.clearClipSelection();
    editorState.setTimeSelection(std::nullopt);
}

} // namespace gedit::ui
