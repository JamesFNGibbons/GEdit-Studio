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

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace gedit::dsp
{
class Parameter;
}

namespace gedit::ui
{

/** A compact, plug-in style knob for one dsp::Parameter on the Master tab: a short label above, a
    value arc (drawn from 0 when the range spans zero, otherwise from the bottom) and the value below.

    Drag up or down to change it (Shift for fine steps), turn the mouse wheel, double-click to reset
    to the default. A drag or a burst of wheel steps is reported as one gesture (onGestureStart /
    onGestureEnd) so the owner can make it one undo step; onChange follows every change. Like
    ParameterControl it changes the parameter it was given (an owner's own copy of the effect).
    Message thread. */
class MasterKnob : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    MasterKnob(dsp::Parameter& parameter, const juce::String& label);
    ~MasterKnob() override;

    std::function<void()> onGestureStart, onGestureEnd, onChange;

    /** Show the parameter's current value. No callbacks. */
    void refresh();

    /** The arc's colour (the accent by default). */
    void setArcColour(juce::Colour colour);

    const dsp::Parameter& getParameter() const noexcept { return parameter; }
    const juce::String& getLabel() const noexcept { return label; }

    /** Normalised position after a drag of `pixelsUp` from `start` (fine: a fifth as fast), 0..1. */
    static float positionAfterDrag(float start, float pixelsUp, bool fine) noexcept;

    static int getPreferredWidth() noexcept;
    static int getPreferredHeight() noexcept;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void enablementChanged() override { repaint(); }

private:
    void timerCallback() override;
    void setPosition(float normalised);

    dsp::Parameter& parameter;
    const juce::String label;
    juce::String valueText; // formatted in refresh() so paint() doesn't allocate
    juce::Colour arcColour;
    float dragStart = 0.0f;
    bool dragging = false;
    bool wheelGesture = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterKnob)
};

} // namespace gedit::ui
