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

#include "TrackHeader.h"

#include "UI/Devices/DeviceBrowser.h"
#include "UI/Theme.h"

#include <algorithm>
#include <optional>

namespace gedit::ui
{

namespace
{
constexpr int titleHeight = theme::clipTitleHeight + 3;
constexpr int reorderThresholdPx = 4;
} // namespace

TrackHeader::TrackHeader(model::Edit& e, model::EditorState& s) : edit(e), editorState(s), mix(e)
{
    setOpaque(true);
    mix.addTo(*this);
    addChildComponent(keyChip);
    mix.meter.setVertical(true);

    swatch.setTooltip("Track colour");
    swatch.onColourChosen = [this](juce::Colour c) { edit.setTrackColour(mix.getTrackId(), c); };
    addAndMakeVisible(swatch);

    name.setFont(theme::font(12.0f, true));
    name.setEditable(false, true, false);
    name.setTooltip("Track name: double-click to rename. Click the header to select the track, drag it to "
                    "reorder, right-click for more.");
    name.setColour(juce::Label::textColourId, theme::textOnAccent);
    name.setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    name.setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    name.setMinimumHorizontalScale(1.0f);
    name.onTextChange = [this]
    {
        const auto text = name.getText().trim();
        if (text.isNotEmpty())
            edit.setTrackName(mix.getTrackId(), text);
        else if (const auto* t = edit.findTrack(mix.getTrackId()))
            name.setText(t->name, juce::dontSendNotification);
    };
    name.addMouseListener(this, false); // clicks on the name select / drag the track too
    addAndMakeVisible(name);

    devicesBadge.setTooltip("This track has devices (EQ, compressor...). Click to show them in the device view.");
    devicesBadge.setWantsKeyboardFocus(false);
    devicesBadge.setColour(juce::TextButton::buttonColourId, theme::trackDevicesBadge);
    devicesBadge.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);
    devicesBadge.onClick = [this]
    {
        editorState.selectTrack(mix.getTrackId());
        if (onShowDevices)
            onShowDevices();
    };
    addChildComponent(devicesBadge);
}

bool TrackHeader::isInterestedInDragSource(const SourceDetails& details)
{
    return DeviceBrowser::typeIdFromDrag(details.description).has_value();
}

void TrackHeader::itemDragEnter(const SourceDetails&)
{
    deviceDropHover = true;
    repaint();
}

void TrackHeader::itemDragExit(const SourceDetails&)
{
    deviceDropHover = false;
    repaint();
}

void TrackHeader::itemDropped(const SourceDetails& details)
{
    deviceDropHover = false;
    repaint();
    if (const auto typeId = DeviceBrowser::typeIdFromDrag(details.description))
    {
        const auto trackId = mix.getTrackId();
        edit.addDevice(model::ChainTarget::track(trackId), *typeId);
        editorState.selectTrack(trackId);
        if (onShowDevices)
            onShowDevices();
    }
}

void TrackHeader::setTrack(const model::Track& track, int index)
{
    mix.setTrack(track, index);
    swatch.setSwatchColour(track.colour);
    if (!name.isBeingEdited())
        name.setText(track.name, juce::dontSendNotification);

    // A track of one file shows that file's key.
    std::optional<model::SourceKey> key;
    double keyConfidence = 0.0;
    if (!track.clips.empty())
    {
        const auto sourceId = track.clips.front().sourceId;
        const bool oneFile = std::all_of(track.clips.begin(), track.clips.end(),
                                         [&sourceId](const model::Clip& c) { return c.sourceId == sourceId; });
        if (const auto* source = oneFile ? edit.findSource(sourceId) : nullptr)
        {
            key = source->key;
            keyConfidence = source->keyConfidence;
        }
    }
    const bool hadKey = keyChip.hasKey();
    keyChip.setKey(key, keyConfidence);
    const bool hasDevices = !track.devices.isEmpty();
    if (keyChip.hasKey() != hadKey || hasDevices != devicesBadge.isVisible())
    {
        devicesBadge.setVisible(hasDevices);
        resized();
    }

    const bool nowSelected = editorState.isTrackSelected(track.id);
    if (track.colour != colour || nowSelected != selected)
    {
        colour = track.colour;
        selected = nowSelected;
        repaint();
    }
}

void TrackHeader::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.fillAll(selected ? theme::control : theme::panelRaised);

    g.setColour(theme::outline);
    g.fillRect(r.removeFromLeft(1));
    g.fillRect(r.removeFromBottom(1));

    g.setColour(selected ? colour.brighter(0.25f) : colour);
    g.fillRect(r.removeFromTop(titleHeight));

    if (selected)
    {
        g.setColour(theme::accent);
        g.fillRect(getLocalBounds().withWidth(2).withTrimmedTop(titleHeight));
    }

    if (reordering || deviceDropHover)
    {
        g.setColour(deviceDropHover ? theme::deviceDropMarker : theme::accent);
        g.drawRect(getLocalBounds(), 2);
    }
}

void TrackHeader::resized()
{
    auto r = getLocalBounds().withTrimmedLeft(1).withTrimmedBottom(1);

    auto title = r.removeFromTop(titleHeight);
    swatch.setBounds(title.removeFromLeft(titleHeight).reduced(4));
    if (keyChip.hasKey())
    {
        const auto chipWidth = keyChip.getPreferredWidth();
        title.removeFromRight(3);
        keyChip.setBounds(title.removeFromRight(chipWidth).withSizeKeepingCentre(chipWidth, theme::keyChipHeight));
    }
    if (devicesBadge.isVisible())
    {
        title.removeFromRight(3);
        devicesBadge.setBounds(title.removeFromRight(22).withSizeKeepingCentre(22, theme::keyChipHeight));
    }
    name.setBounds(title.withTrimmedRight(2));

    r.reduce(4, 3);
    mix.meter.setBounds(r.removeFromRight(6));
    r.removeFromRight(3);

    auto row = r.removeFromTop(juce::jmin(18, r.getHeight()));
    mix.activator.setBounds(row.removeFromLeft(24));
    row.removeFromLeft(2);
    mix.solo.setBounds(row.removeFromLeft(18));
    row.removeFromLeft(4);
    mix.pan.setBounds(row.removeFromRight(30));
    row.removeFromRight(2);
    mix.volume.setBounds(row);
}

void TrackHeader::mouseDown(const juce::MouseEvent& event)
{
    const auto e = event.getEventRelativeTo(this);
    const auto& id = mix.getTrackId();
    reordering = false;

    if (e.mods.isPopupMenu())
    {
        juce::Component::SafePointer<TrackHeader> safe(this);
        showTrackMenu(
            edit, editorState, id, *this,
            [safe]
            {
                if (safe != nullptr)
                    safe->startRename();
            },
            stemActions);
        return;
    }

    if (e.mods.isShiftDown() || e.mods.isCommandDown())
    {
        auto ids = editorState.getSelectedTracks();
        if (ids.contains(id))
            ids.removeFirstMatchingValue(id);
        else
            ids.add(id);
        editorState.setSelectedTracks(ids);
    }
    else
    {
        editorState.selectTrack(id);
    }
    // Selecting a track drops the clip and time selection, so Delete acts on the track.
    editorState.clearClipSelection();
    editorState.setTimeSelection(std::nullopt);
}

void TrackHeader::mouseDrag(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu() || name.isBeingEdited())
        return;
    const auto e = event.getEventRelativeTo(this);
    if (!reordering && std::abs(e.getDistanceFromDragStartY()) < reorderThresholdPx)
        return;

    if (!reordering)
    {
        reordering = true;
        repaint();
    }
    if (onReorderDrag && getParentComponent() != nullptr)
        onReorderDrag(e.getEventRelativeTo(getParentComponent()).getPosition().y);
}

void TrackHeader::mouseUp(const juce::MouseEvent&)
{
    if (!reordering)
        return;
    reordering = false;
    repaint();
    if (onReorderEnd)
        onReorderEnd(true);
}

} // namespace gedit::ui
