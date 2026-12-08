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

#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Mixer/TrackMixControls.h"
#include "UI/Widgets/ColourSwatch.h"
#include "UI/Widgets/KeyChip.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** One track's header on the right of its lane (Ableton keeps them there): a title bar in the
    track colour with a colour swatch, the name (double-click to rename) and the Camelot key of the
    track's file when it has one, then the track activator, Solo, volume and pan, and a small meter.

    Click selects the track (Shift/Cmd adds to the selection), right-click opens the track menu,
    and dragging the header up or down reorders tracks (reported through onReorderDrag /
    onReorderEnd; the arrangement does the move). Everything else goes through model::Edit.
    Message thread. */
class TrackHeader : public juce::Component, public juce::DragAndDropTarget
{
public:
    TrackHeader(model::Edit&, model::EditorState&);

    /** Show a track's values. Call on every edit or selection change. */
    void setTrack(const model::Track&, int index);
    const juce::Uuid& getTrackId() const noexcept { return mix.getTrackId(); }

    void updateMeter(const engine::AudioEngine& engine) { mix.updateMeter(engine); }
    /** Start editing the name. */
    void startRename() { name.showEditor(); }
    /** Offer "Separate Stems" in the right-click menu (nullptr: don't). Not owned; must outlive the header. */
    void setStemMenuActions(const StemMenuActions* actions) noexcept { stemActions = actions; }

    /** While dragging the header: the pointer's y in the parent. */
    std::function<void(int parentY)> onReorderDrag;
    /** The reorder drag finished (commit = false if it was cancelled). */
    std::function<void(bool commit)> onReorderEnd;
    /** The track's devices were asked for (its "FX" badge clicked, or a device dropped on it). */
    std::function<void()> onShowDevices;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    // DragAndDropTarget: drop a device from the device browser to add it to the track.
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

private:
    model::Edit& edit;
    model::EditorState& editorState;

    TrackMixControls mix;
    ColourSwatch swatch;
    juce::Label name;
    /** The key of the file the track plays, if all its clips come from one file with a known key. */
    KeyChip keyChip{KeyChip::Style::compact};
    /** "FX": the track has devices. Click to show them in the device view. */
    juce::TextButton devicesBadge{"FX"};
    bool deviceDropHover = false;
    juce::Colour colour;
    bool selected = false;
    bool reordering = false;
    const StemMenuActions* stemActions = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackHeader)
};

} // namespace gedit::ui
