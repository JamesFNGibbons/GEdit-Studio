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

#include "DSP/Framework/Parameter.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace gedit::ui
{

/** A generic control for one dsp::Parameter on a device card, chosen from the parameter's range:
    - a stepped 0..1 parameter is an on/off toggle,
    - a stepped parameter with up to 12 named steps ("Low Shelf", "Bell") is a choice (segmented when it
      has three or fewer, a drop-down otherwise),
    - anything else is a rotary knob with a value popup while dragging (double-click resets it).

    It changes the parameter it was given (a card's own copy of the effect, never one the audio thread
    plays) and reports the change; the card stores the new state in the Edit, which updates playback.
    Every control has a tooltip built from the parameter's name, range and default. Message thread. */
class ParameterControl : public juce::Component
{
public:
    enum class Kind
    {
        knob,
        toggle,
        choice
    };

    explicit ParameterControl(dsp::Parameter& parameter);

    /** Which control suits `parameter`. */
    static Kind kindOf(const dsp::Parameter& parameter);
    Kind getKind() const noexcept { return kind; }

    /** Show the parameter's current value (after an undo, a preset...). Doesn't call the callbacks. */
    void refresh();

    /** A drag (or a single click change) starts and ends: the card groups it into one undo step. */
    std::function<void()> onGestureStart, onGestureEnd;
    /** The parameter's value changed from this control. */
    std::function<void()> onChange;

    int getPreferredWidth() const noexcept;
    int getPreferredHeight() const noexcept;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void changeTo(float plainValue);
    juce::String makeTooltip() const;

    dsp::Parameter& parameter;
    const Kind kind;
    int numSteps = 0; // choices: how many

    juce::Slider knob{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};
    ToggleTextButton toggle;
    juce::ComboBox combo;
    juce::OwnedArray<juce::TextButton> segments;
    bool updating = false;
    juce::String valueText; // the knob's value, formatted in refresh() so paint() doesn't allocate

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterControl)
};

} // namespace gedit::ui
