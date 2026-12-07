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

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::ui
{

/** Small flat button with a short text label that lights up in a colour while its toggle state is
    on, like Ableton's track activator and solo buttons. Styled to match IconButton. The owner
    drives the toggle state from the model (setToggleState(..., dontSendNotification)) and handles
    onClick. Message thread. */
class ToggleTextButton : public juce::Button
{
public:
    ToggleTextButton(const juce::String& text, juce::Colour onColour);

    void setOnColour(juce::Colour c);
    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;

private:
    juce::Colour onColour;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToggleTextButton)
};

} // namespace gedit::ui
