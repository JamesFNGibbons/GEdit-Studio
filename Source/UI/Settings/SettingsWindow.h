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

#include "UI/Settings/SettingsPage.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace gedit::ui
{

/** The Settings window (GEdit Studio > Settings..., Cmd+,): a sidebar listing the pages on the left
    and the selected page on the right, under its title. Pages are added once, in sidebar order, by
    whoever creates the window; other parts of the app open a page by id with showPage() (e.g. the
    v1.2 stems wizard links to "models").

    A normal window, not modal: closing it (or Esc) hides it and keeps the pages alive, so showing it
    again is instant and returns to the page last shown. Message thread only. */
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow();
    ~SettingsWindow() override;

    /** Adds `page` at the end of the sidebar and takes ownership. Returns false, deleting the page,
        if its id is empty or another page already has it. Message thread. */
    bool addPage(std::unique_ptr<SettingsPage> page);

    /** Shows the window and brings it to the front on page `id`. An empty or unknown id keeps the page
        last shown (the first page the first time). The first time the window is shown it is
        centred on `centreAround` (or the screen if null). Message thread. */
    void showPage(const juce::String& id = {}, juce::Component* centreAround = nullptr);

    /** The id of the page shown (or that will be when the window is next shown); empty with no pages. */
    juce::String getCurrentPageId() const;

    /** The page with `id`, or nullptr. */
    SettingsPage* findPage(const juce::String& id) const;

    void closeButtonPressed() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    class Content;
    Content* content = nullptr; // owned by the window (setContentOwned)
    bool hasBeenPositioned = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsWindow)
};

} // namespace gedit::ui
