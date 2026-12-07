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

#include <array>
#include <optional>

namespace gedit::ui
{

/** The app's top-level sections, in the order the section switcher shows them. Studio is the
    arrangement workspace (browser, overview, arrangement, clip detail and mixer); the others are
    whole-window workspaces of their own. */
enum class Section
{
    studio,
    stems,
    restore,
    master,
    library,
    export_ // `export` is a keyword
};

/** Everything the UI needs to show a section. Plain data; any thread. */
struct SectionInfo
{
    Section section;
    /** Stable id saved in the settings. Never change one once released. */
    const char* id;
    /** Name shown in the switcher and as the section's title. */
    const char* name;
    /** One line on what the section is (or will be) for. */
    const char* description;
};

constexpr int numSections = 6;

/** All sections in switcher order. Any thread. */
const std::array<SectionInfo, numSections>& getAllSections();

/** The info for one section. Any thread. */
const SectionInfo& getSectionInfo(Section);

/** The section saved under `id`, or nullopt for an unknown id (e.g. from a newer version). Any thread. */
std::optional<Section> sectionFromId(const juce::String& id);

/** 1-based position in the switcher, used for the section's keyboard shortcut (Cmd+Alt+number). */
int getSectionNumber(Section);

/** The section at 1-based position `number`, or nullopt when out of range. Any thread. */
std::optional<Section> sectionFromNumber(int number);

} // namespace gedit::ui
