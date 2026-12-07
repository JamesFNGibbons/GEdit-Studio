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

#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace gedit::ui
{

/** The box above the track headers, beside the overview strip: names the strip and switches it
    between showing the whole mix and following the arrangement's zoom. Owned by the main component;
    message thread only. */
class OverviewHeader : public juce::Component
{
public:
    OverviewHeader();

    /** Show which mode is on; doesn't call onModeChosen. */
    void setFollowsView(bool follow);
    /** The user picked a mode: true = follow the arrangement, false = whole mix. */
    std::function<void(bool follow)> onModeChosen;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    ToggleTextButton wholeButton, followButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OverviewHeader)
};

} // namespace gedit::ui
