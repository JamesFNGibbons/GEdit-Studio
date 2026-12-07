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

#include "UI/Sections/Section.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

namespace gedit::ui
{

/** The control bar's section switcher: a segmented control with one segment per section
    (Studio, Stems, Restore, Master, Library, Export), the current one lit in the accent colour.
    In compact mode, for narrow windows, it is a single button naming the current section that
    opens a menu of all of them.

    It only reports clicks (onSectionChosen); the owner switches the section and calls
    setSection() so the switcher always shows the real state. Message thread only. */
class SectionSwitcher : public juce::Component
{
public:
    SectionSwitcher();
    ~SectionSwitcher() override;

    /** Called when the user picks a section (even the current one). */
    std::function<void(Section)> onSectionChosen;

    /** Show `section` as the current one. Doesn't call onSectionChosen. */
    void setSection(Section section);
    Section getSection() const { return current; }

    /** Use the single menu button instead of the row of segments. */
    void setCompact(bool shouldBeCompact);
    bool isCompact() const { return compact; }

    /** The width the switcher wants in either mode. */
    static int getPreferredWidth(bool compactMode);

    /** The keyboard shortcut that switches to `section`: Cmd+Alt+1..6 (Ctrl+Alt on Windows/Linux). */
    static juce::KeyPress getShortcut(Section section);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Segment;
    void showMenu();

    std::array<std::unique_ptr<Segment>, numSections> segments;
    std::unique_ptr<Segment> menuButton;
    Section current = Section::studio;
    bool compact = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SectionSwitcher)
};

} // namespace gedit::ui
