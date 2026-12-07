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

namespace gedit::ui
{

/** The empty state shown for a section that isn't built yet: a "Coming soon" badge, the section's
    name, a line on what it will do and a button back to Studio, centred over a faint waveform.
    SectionHost owns one per section until a real panel replaces it. Message thread only. */
class ComingSoonPanel : public juce::Component
{
public:
    explicit ComingSoonPanel(Section section);

    Section getSection() const { return section; }

    /** The "Back to Studio" button was clicked. */
    std::function<void()> onBackToStudio;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    /** The title, description and badge, laid out around the button; recomputed in resized(). */
    juce::Rectangle<int> badgeArea, titleArea, descriptionArea, hintArea;
    juce::Path wave; // built in resized() so paint() doesn't allocate

    Section section;
    juce::TextButton backButton{"Back to Studio"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ComingSoonPanel)
};

} // namespace gedit::ui
