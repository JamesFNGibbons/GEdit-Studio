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

namespace gedit::ui
{

/** The thin bar over the Studio's bottom panel that switches what it shows, as segments ("Clip |
    Restore", and any other view added with addTab()). It only reports the choice; the owner shows
    the matching view. Message thread. */
class DetailTabBar : public juce::Component
{
public:
    DetailTabBar();

    /** Adds a segment and returns its index (0 for the first). */
    int addTab(const juce::String& name, const juce::String& tooltip);

    /** Shows `index` as the chosen tab, without calling onTabChosen. */
    void setCurrentTab(int index);
    int getCurrentTab() const noexcept { return current; }
    int getNumTabs() const noexcept { return tabs.size(); }

    /** The user picked tab `index`. */
    std::function<void(int index)> onTabChosen;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    juce::OwnedArray<juce::TextButton> tabs;
    int current = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DetailTabBar)
};

} // namespace gedit::ui
