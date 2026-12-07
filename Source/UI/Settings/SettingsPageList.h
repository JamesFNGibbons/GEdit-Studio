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

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

namespace gedit::ui
{

/** What the Settings window shows for one page in its sidebar. Plain data. */
struct SettingsPageInfo
{
    /** Stable id, used to open the page directly (e.g. "audio", "models"). Never change one once released. */
    juce::String id;
    /** Name shown in the sidebar and as the page's heading. */
    juce::String title;
    /** Name of the sidebar icon (see icons::byName); an unknown or empty name shows no icon. */
    juce::String iconName;
};

/** The Settings window's pages in sidebar order, and which one to show for a request. Pure logic, so
    it can be tested without a window. Message thread only. */
class SettingsPageList
{
public:
    /** Adds a page at the end. Returns false, adding nothing, if the id is empty or already listed. */
    bool add(SettingsPageInfo info);

    int size() const noexcept { return static_cast<int>(pages.size()); }
    bool isEmpty() const noexcept { return pages.empty(); }

    /** The page at `index` (0 <= index < size()). */
    const SettingsPageInfo& operator[](int index) const;

    /** Position of the page with `id`, or nullopt if there is none. */
    std::optional<int> indexOf(const juce::String& id) const;

    /** The page to show when `id` is asked for while `current` is showing: `id` if it is listed,
        otherwise `current` if valid, otherwise the first page. -1 when there are no pages. */
    int resolve(const juce::String& id, int current) const;

private:
    std::vector<SettingsPageInfo> pages;
};

} // namespace gedit::ui
