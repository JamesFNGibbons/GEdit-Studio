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

#include "TimelineStrip.h"

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** Beat-time ruler along the top of the arrangement: bar numbers, beat/grid ticks, the loop
    brace and the insert marker / playhead flag.

    Mouse:
      - drag the loop brace body to move it, its ends to resize it (snapped; Cmd = no snap);
      - double-click the brace to toggle the loop;
      - click elsewhere to set the insert marker and playhead (snapped);
      - drag elsewhere: up/down zooms around the click point, left/right scrolls (like Ableton). */
class BarRuler : public TimelineStrip
{
public:
    BarRuler(model::Edit&, model::EditorState&, TimelineZoom&, engine::AudioEngine&);

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    enum class Zone
    {
        none,
        braceBody,
        braceStart,
        braceEnd
    };
    enum class Drag
    {
        none,
        brace,
        scrub
    };

    Zone zoneAt(juce::Point<int> p) const;
    juce::Rectangle<float> braceBounds() const;

    engine::AudioEngine& engine;

    Drag drag = Drag::none;
    Zone dragZone = Zone::none;
    Zone hoverZone = Zone::none;
    model::LoopRegion loopAtDown;
    double beatAtDown = 0.0;
    double ppbAtDown = 1.0;
    bool scrubMoved = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BarRuler)
};

} // namespace gedit::ui
