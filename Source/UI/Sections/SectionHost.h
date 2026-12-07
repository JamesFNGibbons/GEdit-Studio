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

/** The window's main area: shows one panel per section and switches between them. Every section
    starts with a ComingSoonPanel; setPanel() puts the real panel in its place (Studio's is the
    arrangement workspace; v1.2's Stems panel will go in the same way). Hidden panels stay alive,
    so switching sections keeps their state, and playback and selection carry on.

    Owned by the main component. Message thread only. */
class SectionHost : public juce::Component
{
public:
    SectionHost();
    ~SectionHost() override;

    /** Asked for a section from inside a panel (e.g. a placeholder's "Back to Studio" button). The
        owner decides and calls setSection(). */
    std::function<void(Section)> onSectionRequested;

    /** Show `panel` for `section` in place of what was there. Not owned: the caller keeps it alive
        for as long as this host. */
    void setPanel(Section section, juce::Component& panel);
    /** Show `panel` for `section`, owned by the host. */
    void setPanel(Section section, std::unique_ptr<juce::Component> panel);

    /** The panel shown for `section` (its placeholder until setPanel() is called). */
    juce::Component& getPanel(Section section) const;
    /** True while `section` still shows its "coming soon" placeholder. */
    bool hasPlaceholder(Section section) const;

    /** Show `section`'s panel and hide the others. */
    void setSection(Section section);
    Section getSection() const { return current; }

    void resized() override;

private:
    static size_t indexOf(Section);
    void install(Section, juce::Component&);

    std::array<std::unique_ptr<juce::Component>, numSections> owned; // placeholders and owned panels
    std::array<juce::Component*, numSections> panels{};              // what each section shows
    std::array<bool, numSections> placeholder{};
    Section current = Section::studio;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SectionHost)
};

} // namespace gedit::ui
