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

#include "UI/Settings/SettingsPageList.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace gedit::ui
{

/** One page of the Settings window (see SettingsWindow): a component with an id, a title and a
    sidebar icon. The window draws the title above the page and scrolls the page when it is taller
    than the window.

    Pages apply each change straight away (there is no OK button) and save it through io::AppSettings.
    Every control needs a tooltip; lay rows out with the theme's settings* sizes so pages match.

    Created and owned by the SettingsWindow it is added to. Message thread only. */
class SettingsPage : public juce::Component
{
public:
    explicit SettingsPage(SettingsPageInfo info);
    ~SettingsPage() override;

    const SettingsPageInfo& getInfo() const noexcept { return info; }

    /** Height the page needs at `width`, or 0 to fill the window. Message thread. */
    virtual int getContentHeight(int width) const;

    /** Called whenever the page is brought to the front, e.g. to show values changed elsewhere. */
    virtual void pageShown();

    /** Set by the window. A page calls it (via contentHeightChanged()) when getContentHeight changes. */
    std::function<void()> onContentHeightChanged;

protected:
    void contentHeightChanged();

    /** Paints a dim one-line explanation in `area`, e.g. under a control. */
    static void drawHint(juce::Graphics&, const juce::String& text, juce::Rectangle<int> area);

private:
    SettingsPageInfo info;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsPage)
};

} // namespace gedit::ui
