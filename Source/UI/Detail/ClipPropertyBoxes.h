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
#include "UI/Widgets/ColourSwatch.h"
#include "UI/Widgets/KeyChip.h"
#include "UI/Widgets/NumberBox.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace gedit::ui
{

/** Facts about the source file that aren't in the model, read once per file. */
struct SourceInfo
{
    double sampleRate = 0.0;
    int numChannels = 0;
};

/** A titled property box (like Ableton's "Clip" / "Sample" boxes in the Clip View). */
class PropertyBox : public juce::Component
{
public:
    static constexpr int titleHeight = 18;
    static constexpr int rowHeight = 18;
    static constexpr int rowGap = 4;
    static constexpr int padding = 6;

    explicit PropertyBox(juce::String title);
    void paint(juce::Graphics&) override;

protected:
    juce::Rectangle<int> getContentArea() const;
    /** Draw a small dim caption (e.g. "Gain") left-aligned in `area`. */
    static void drawCaption(juce::Graphics&, juce::Rectangle<int> area, const juce::String& text);
    static void styleButton(juce::TextButton&);

private:
    juce::String title;
};

//==============================================================================================
/** "Clip" box: name, colour, gain. */
class ClipBox : public PropertyBox
{
public:
    static constexpr int preferredWidth = 156;

    explicit ClipBox(model::Edit&);
    /** Show this clip's values (call on every edit/selection change; safe mid-drag). */
    void update(const model::Clip&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    model::Edit& edit;
    std::optional<juce::Uuid> clipId;

    ColourSwatch swatch;
    juce::Label nameLabel;
    NumberBox gainBox;
    juce::Rectangle<int> gainCaption;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipBox)
};

//==============================================================================================
/** "Sample" box: source file facts and its detected key, tempo (BPM, ÷2 / ×2), the clip's source Start/End, and the
    first downbeat ("Set 1.1.1" + nudge). */
class SampleBox : public PropertyBox
{
public:
    static constexpr int preferredWidth = 206;

    explicit SampleBox(model::Edit&);
    void update(const model::Clip&, const SourceInfo&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    const model::Clip* getClip() const;
    const model::Source* getSource() const;
    /** Set the clip's source tempo and bar 1 (the project grid for the first source). */
    void setSourceGrid(std::optional<double> bpm, std::optional<double> firstBeatSeconds);
    void nudgeFirstBeat(double direction);
    /** Places the key chip at the right of the file row and gives the file name the rest. */
    void layoutFileRow();
    void wrapInGesture(NumberBox&, const juce::String& name);

    model::Edit& edit;
    std::optional<juce::Uuid> clipId;

    juce::String fileName, infoText;
    KeyChip keyChip;
    juce::Rectangle<int> fileRow, fileNameArea, infoRow, bpmCaption, startCaption, endCaption;

    NumberBox bpmBox, startBox, endBox;
    juce::TextButton halveButton, doubleButton, setFirstBeatButton, nudgeLeftButton, nudgeRightButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleBox)
};

//==============================================================================================
/** "Warp / Pitch" box (issues #32 and #33): the clip's Warp switch with its source's original tempo,
    its transposition in semitones and cents, formant preservation, its warp markers (issue #34: Auto-Warp
    places them from the source's detected beats, Clear removes them, and the count is shown) and the key
    it plays in (the source's detected key moved by the transposition, with its Camelot code). Every
    change goes through Edit, so it is undoable; a drag on a number is one undo step. */
class WarpBox : public PropertyBox
{
public:
    static constexpr int preferredWidth = 220;

    WarpBox(model::Edit&, model::EditorState&);
    /** Show this clip's values (call on every edit/selection change; safe mid-drag). */
    void update(const model::Clip&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void wrapInGesture(NumberBox&, const juce::String& name);

    model::Edit& edit;
    model::EditorState& editorState;
    std::optional<juce::Uuid> clipId;

    juce::TextButton warpButton, formantsButton, autoWarpButton, clearMarkersButton;
    juce::String markerCount;
    juce::Rectangle<int> markerCountArea;
    NumberBox transposeBox, centsBox;
    KeyChip keyChip;
    juce::String originalTempo;
    juce::Rectangle<int> tempoArea, transposeCaption, centsCaption, keyCaption, keyArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WarpBox)
};

} // namespace gedit::ui
