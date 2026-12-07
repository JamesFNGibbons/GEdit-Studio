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

#include <functional>

namespace gedit::ui
{

/** Clickable colour chip; opens a small grid of the clip/track palette (model::clipColourForIndex)
    and reports the pick through onColourChosen. Message thread. */
class ColourSwatch : public juce::Component, public juce::SettableTooltipClient
{
public:
    ColourSwatch();

    void setSwatchColour(juce::Colour c);
    juce::Colour getSwatchColour() const noexcept { return colour; }
    std::function<void(juce::Colour)> onColourChosen;

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    juce::Colour colour;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ColourSwatch)
};

} // namespace gedit::ui
