/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

namespace gedit::ui
{

/** The Restore section: an overview of every track's audio for batch work. One row per track with
    audio (its colour, name and file, the analysis score and source guess, and whether it plays the
    original or the restored version), plus "Analyse All" and "Restore All" (each track in Auto mode).
    Clicking a row opens that track in the Studio's bottom Restore view, where the real work happens.

    It doesn't run anything itself: the app fills the rows (setRows()) and reports a batch's progress
    (setBusy()). Message thread only. */
class RestoreOverviewPanel : public juce::Component, public juce::TooltipClient
{
public:
    /** One track's row. */
    struct Row
    {
        juce::Uuid trackId;
        juce::String name;
        juce::Colour colour;
        juce::String fileName;
        std::optional<float> score; ///< 0..100; nullopt until analysed
        juce::String sourceGuess;
        bool analysing = false;
        bool hasRestored = false;
        bool usingRestored = false;

        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
        bool operator==(const Row&) const = default;
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
    };

    RestoreOverviewPanel();

    void setRows(std::vector<Row> rows);
    /** While a batch runs its buttons give way to Cancel and `status` says how far it is. */
    void setBusy(bool busy, const juce::String& status = {});

    std::function<void()> onAnalyseAll;
    std::function<void()> onRestoreAll;
    std::function<void()> onCancel;
    /** A row was clicked: show that track's Restore view. */
    std::function<void(const juce::Uuid& trackId)> onOpenTrack;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    int rowAt(juce::Point<int> p) const;
    void updateControls();

    std::vector<Row> rows;
    bool busy = false;
    juce::String status;
    int hoverRow = -1;
    juce::Rectangle<int> titleArea, subtitleArea, listArea, statusArea;

    juce::TextButton analyseAllButton{"Analyse All"}, restoreAllButton{"Restore All"}, cancelButton{"Cancel"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestoreOverviewPanel)
};

} // namespace gedit::ui
