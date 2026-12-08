/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

namespace gedit::ui
{

/** One-line bar along the bottom of the window, in the spirit of Ableton's Info View.

    Left: the tooltip of whatever is under the mouse (any component that is, or sits inside, a
    juce::TooltipClient with a non-empty tooltip), or a temporary message set with setMessage().
    Right: a short list of keyboard hints, and to their left the progress of a background task
    (e.g. "Separating Song.wav" and a bar) while one runs, so it is visible from every section.

    Preferred height: theme::statusBarHeight. */
class StatusBar : public juce::Component, private juce::Timer
{
public:
    StatusBar();
    ~StatusBar() override;

    /** Show a temporary message (e.g. "Split clip") for ~3 s, then go back to hover help. */
    void setMessage(const juce::String&);

    /** Show a background task's progress until clearProgress(): `label` and a bar filled to
        `progress` (0..1, or below 0 for "working, no estimate"). Call again to update it. */
    void setProgress(const juce::String& label, float progress);
    void clearProgress();
    bool isShowingProgress() const noexcept { return progressLabel.isNotEmpty(); }

    /** Replace the keyboard hints shown on the right. */
    void setHintText(const juce::String&);

    void paint(juce::Graphics&) override;

private:
    /** Receives every mouse event in the app (Desktop global listener). Kept separate from the
        StatusBar's own MouseListener so the bar's own mouse handling is unaffected. */
    struct GlobalMouseWatcher : public juce::MouseListener
    {
        explicit GlobalMouseWatcher(StatusBar& o) : owner(o) {}
        void mouseMove(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseEnter(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseExit(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseDrag(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseUp(const juce::MouseEvent&) override { owner.updateHoverText(); }
        StatusBar& owner;
    };

    void timerCallback() override;
    void updateHoverText();
    static juce::String findTooltipFor(juce::Component*);

    GlobalMouseWatcher watcher{*this};
    juce::String hoverText, message, hints;
    juce::String progressLabel; ///< empty: no task running
    float progress = -1.0f;
    double messageExpiryMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StatusBar)
};

} // namespace gedit::ui
