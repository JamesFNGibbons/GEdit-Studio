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

#include "UI/Sections/Section.h"

namespace gedit::ui
{

const std::array<SectionInfo, numSections>& getAllSections()
{
    static const std::array<SectionInfo, numSections> sections{{
        {Section::studio, "studio", "Studio",
         "Chop, arrange and mix your edit: browser, overview, arrangement, clip detail and mixer."},
        {Section::stems, "stems", "Stems",
         "AI stem separation: split any track into vocals, drums, bass and instruments."},
        {Section::restore, "restore", "Restore",
         "Clean up old recordings: de-click, de-crackle, de-hiss, de-hum and de-clip."},
        {Section::master, "master", "Master",
         "Finish the mix: loudness, EQ, dynamics, a limiter and a mastering assistant."},
        {Section::library, "library", "Library", "Your music collection: browse, tag and organise your tracks."},
        {Section::export_, "export", "Export", "Render and batch export your edits in the formats you need."},
    }};
    return sections;
}

const SectionInfo& getSectionInfo(Section section)
{
    return getAllSections()[static_cast<size_t>(getSectionNumber(section) - 1)];
}

std::optional<Section> sectionFromId(const juce::String& id)
{
    for (const auto& info : getAllSections())
        if (id == info.id)
            return info.section;
    return std::nullopt;
}

int getSectionNumber(Section section) { return static_cast<int>(section) + 1; }

std::optional<Section> sectionFromNumber(int number)
{
    if (number < 1 || number > numSections)
        return std::nullopt;
    return static_cast<Section>(number - 1);
}

} // namespace gedit::ui
