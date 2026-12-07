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

#include "Model/Source.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

namespace gedit::ui
{

/** A small read-only chip showing a file's detected musical key: "A min · 8A" (standard notation and
    Camelot), or just "8A" in the compact style. A dot in the Camelot number's colour comes first. A
    low-confidence key is drawn faint; the tooltip explains Camelot and gives the confidence.

    Mouse clicks and drags pass through to the parent (so a chip on a draggable header doesn't get in
    the way); hovering shows the tooltip. Owned by the component it sits in. Message thread. */
class KeyChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Style
    {
        full,   ///< "A min · 8A"
        compact ///< "8A"
    };

    /** Below this confidence the key is shown faint and called a guess. */
    static constexpr double lowConfidence = 0.15;

    explicit KeyChip(Style style = Style::full);

    /** Shows `key` (nothing when nullopt) detected with `confidence` 0..1. Message thread. */
    void setKey(std::optional<model::SourceKey> key, double confidence);

    bool hasKey() const noexcept { return key.has_value(); }

    /** The width the chip needs for its text. Message thread. */
    int getPreferredWidth() const;

    /** "A min · 8A" (full) or "8A" (compact). Any thread. */
    static juce::String getLabel(const model::SourceKey& key, Style style = Style::full);
    /** The tooltip for a key detected with `confidence`. Any thread. */
    static juce::String getTooltip(const model::SourceKey& key, double confidence);

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    Style style;
    std::optional<model::SourceKey> key;
    double confidence = 0.0;
    juce::String label;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyChip)
};

} // namespace gedit::ui
