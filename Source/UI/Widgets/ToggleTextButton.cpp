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

#include "ToggleTextButton.h"

#include "UI/Theme.h"

namespace gedit::ui
{

ToggleTextButton::ToggleTextButton(const juce::String& text, juce::Colour c) : juce::Button(text), onColour(c)
{
    setButtonText(text);
    setWantsKeyboardFocus(false);
}

void ToggleTextButton::setOnColour(juce::Colour c)
{
    onColour = c;
    repaint();
}

void ToggleTextButton::paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    const bool on = getToggleState();

    auto fill = on ? onColour : theme::control;
    if (isButtonDown)
        fill = fill.brighter(0.2f);
    else if (isMouseOver)
        fill = on ? fill.brighter(0.1f) : theme::controlHover;
    if (!isEnabled())
        fill = fill.withMultipliedAlpha(0.5f);

    g.setColour(fill);
    g.fillRoundedRectangle(bounds, theme::cornerRadius);
    g.setColour(theme::outline);
    g.drawRoundedRectangle(bounds, theme::cornerRadius, 1.0f);

    g.setColour(on ? theme::textOnAccent : theme::textDim);
    g.setFont(theme::font(juce::jmin(11.0f, bounds.getHeight() * 0.7f), true));
    g.drawText(getButtonText(), bounds, juce::Justification::centred, false);
}

} // namespace gedit::ui
