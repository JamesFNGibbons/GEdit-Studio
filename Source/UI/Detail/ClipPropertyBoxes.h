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

#include "Model/Edit.h"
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
/** Clickable colour chip; opens a small grid of the clip palette. */
class ColourSwatch : public juce::Component, public juce::SettableTooltipClient
{
public:
    ColourSwatch();
    void setSwatchColour(juce::Colour c);
    std::function<void(juce::Colour)> onColourChosen;

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    juce::Colour colour;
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
/** "Sample" box: source file facts, tempo (BPM, ÷2 / ×2), the clip's source Start/End, and the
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
    void nudgeFirstBeat(double direction);
    void wrapInGesture(NumberBox&, const juce::String& name);

    model::Edit& edit;
    std::optional<juce::Uuid> clipId;

    juce::String fileName, infoText;
    juce::Rectangle<int> fileRow, infoRow, bpmCaption, startCaption, endCaption;

    NumberBox bpmBox, startBox, endBox;
    juce::TextButton halveButton, doubleButton, setFirstBeatButton, nudgeLeftButton, nudgeRightButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleBox)
};

} // namespace gedit::ui
