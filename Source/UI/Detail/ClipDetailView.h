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

#include "ClipPropertyBoxes.h"
#include "SampleEditor.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

class SourceThumbnails;

/** Bottom panel showing the focused clip, in the spirit of Ableton's Clip View.

    Left: compact "Clip" (name, colour, gain) and "Sample" (file facts, BPM, ÷2/×2, Start/End,
    Set 1.1.1, first-beat nudge) and "Warp / Pitch" (warp, transpose, cents, formants and the
    resulting key, plus the warp markers' Auto-Warp, Clear and count) property boxes. Right: the SampleEditor with the whole source
    waveform, grid, the clip's region handles and the first-downbeat marker.

    Shows a dim hint when no clip is focused. Follows Edit (including undo/redo), EditorState and
    SourceThumbnails changes. Works on the focused clip's own source, on any track. */
class ClipDetailView : public juce::Component, private model::Edit::Listener, private juce::ChangeListener
{
public:
    ClipDetailView(model::Edit&, model::EditorState&, engine::AudioEngine&, SourceThumbnails&);
    ~ClipDetailView() override;

    /** Height the panel is designed for (title + five property rows). */
    static constexpr int preferredHeight = 150;
    /** Below this height the property boxes start clipping. */
    static constexpr int minimumHeight = 132;

    /** Mark the restoration analysis's problem regions in the sample editor (nullptr: none). Not
        owned; must outlive the view. */
    void setRestoreRegions(const RestoreRegions* regions) { sampleEditor.setRestoreRegions(regions); }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    /** Pull everything from the model into the child components. */
    void refresh();
    void updateSourceInfo(const juce::File& file);

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;
    SourceThumbnails& thumbnails;

    ClipBox clipBox;
    SampleBox sampleBox;
    WarpBox warpBox;
    SampleEditor sampleEditor;

    bool hasClip = false;
    juce::File infoFile; // file sourceInfo was read from
    SourceInfo sourceInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipDetailView)
};

} // namespace gedit::ui
