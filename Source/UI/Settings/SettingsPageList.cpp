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

#include "UI/Settings/SettingsPageList.h"

namespace gedit::ui
{

bool SettingsPageList::add(SettingsPageInfo info)
{
    if (info.id.isEmpty() || indexOf(info.id).has_value())
        return false;

    pages.push_back(std::move(info));
    return true;
}

const SettingsPageInfo& SettingsPageList::operator[](int index) const
{
    jassert(index >= 0 && index < size());
    return pages[static_cast<size_t>(index)];
}

std::optional<int> SettingsPageList::indexOf(const juce::String& id) const
{
    for (size_t i = 0; i < pages.size(); ++i)
        if (pages[i].id == id)
            return static_cast<int>(i);
    return std::nullopt;
}

int SettingsPageList::resolve(const juce::String& id, int current) const
{
    if (pages.empty())
        return -1;
    if (const auto index = indexOf(id))
        return *index;
    if (current >= 0 && current < size())
        return current;
    return 0;
}

} // namespace gedit::ui
