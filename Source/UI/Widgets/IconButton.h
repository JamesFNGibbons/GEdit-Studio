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

#include <optional>

namespace gedit::ui
{

/** Small flat button showing a vector icon (see Icons.h), styled to match GEditLookAndFeel's
    TextButtons: control-coloured fill, 1px dark outline, lighter on hover.

    When its toggle state is on it can light up in two ways, set with setOnColours():
      - a fill colour for the whole button (e.g. loop / metronome: orange body, dark icon), or
      - just an icon colour (e.g. play: green triangle on the normal body).
    Use setClickingTogglesState(true) for a self-toggling button, or drive the toggle state from
    outside with setToggleState(..., dontSendNotification) to reflect a model value. */
class IconButton : public juce::Button
{
public:
    IconButton(const juce::String& name, juce::Path iconPath);

    void setIcon(juce::Path iconPath);
    /** Colours used while the toggle state is on. Pass std::nullopt for `fill` to keep the normal
        body colour and only recolour the icon. */
    void setOnColours(std::optional<juce::Colour> fill, juce::Colour icon);
    /** Fraction of the button height the icon occupies (default 0.45). */
    void setIconScale(float proportionOfHeight);

    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;

private:
    juce::Path icon;
    std::optional<juce::Colour> onFill;
    juce::Colour onIcon;
    float iconScale = 0.45f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IconButton)
};

} // namespace gedit::ui
