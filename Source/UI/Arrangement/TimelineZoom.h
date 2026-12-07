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

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <functional>

namespace gedit::ui
{

/** Horizontal zoom + scroll state shared by every strip of the arrangement (rulers, lane).

    All strips share the same x origin (their left edge) and width, so one beat <-> x mapping
    serves them all. x is in pixels relative to that left edge. Changes are reported
    synchronously through onChange so the rulers, lane and scrollbar move in lock-step. */
class TimelineZoom
{
public:
    static constexpr double defaultPixelsPerBeat = 24.0;
    /** Deepest zoom: a 1/64 note (1/16 beat) spans 128 px. */
    static constexpr double maxPixelsPerBeat = 2048.0;

    double getPixelsPerBeat() const noexcept { return pixelsPerBeat; }
    /** Timeline beat at the left edge of the view. */
    double getScrollBeats() const noexcept { return scrollBeats; }
    int getViewWidth() const noexcept { return viewWidth; }
    double getVisibleBeats() const noexcept { return viewWidth / pixelsPerBeat; }
    double getEndBeats() const noexcept { return scrollBeats + getVisibleBeats(); }

    double beatToX(double beat) const noexcept { return (beat - scrollBeats) * pixelsPerBeat; }
    double xToBeat(double x) const noexcept { return scrollBeats + x / pixelsPerBeat; }
    float beatToXf(double beat) const noexcept { return static_cast<float>(beatToX(beat)); }

    /** Smallest zoom allowed, i.e. how much of the song may be in view at once. */
    void setMinPixelsPerBeat(double minPpb)
    {
        minPixelsPerBeat = juce::jlimit(1.0e-4, maxPixelsPerBeat, minPpb);
        if (pixelsPerBeat < minPixelsPerBeat)
            setPixelsPerBeat(minPixelsPerBeat, 0.0);
    }
    double getMinPixelsPerBeat() const noexcept { return minPixelsPerBeat; }

    void setViewWidth(int w)
    {
        if (w != viewWidth)
        {
            viewWidth = juce::jmax(1, w);
            changed();
        }
    }

    void setScrollBeats(double beats)
    {
        beats = juce::jmax(0.0, beats);
        if (!juce::approximatelyEqual(beats, scrollBeats))
        {
            scrollBeats = beats;
            changed();
        }
    }

    /** Change the zoom keeping the beat under `anchorX` where it is. */
    void setPixelsPerBeat(double ppb, double anchorX)
    {
        ppb = juce::jlimit(minPixelsPerBeat, maxPixelsPerBeat, ppb);
        if (juce::approximatelyEqual(ppb, pixelsPerBeat))
            return;

        const auto anchorBeat = xToBeat(anchorX);
        pixelsPerBeat = ppb;
        scrollBeats = juce::jmax(0.0, anchorBeat - anchorX / pixelsPerBeat);
        changed();
    }

    /** Show [start, end] across the whole view. */
    void showRange(double start, double end)
    {
        if (end <= start)
            return;
        pixelsPerBeat = juce::jlimit(minPixelsPerBeat, maxPixelsPerBeat, viewWidth / (end - start));
        scrollBeats = juce::jmax(0.0, start);
        changed();
    }

    std::function<void()> onChange;

private:
    void changed()
    {
        if (onChange)
            onChange();
    }

    double pixelsPerBeat = defaultPixelsPerBeat;
    double minPixelsPerBeat = 0.05;
    double scrollBeats = 0.0;
    int viewWidth = 1;
};

/** Which grid lines and labels to draw at the current zoom. Shared by the rulers and the lane
    so they always agree. */
struct GridLevels
{
    int beatsPerBar = 4;
    int barsPerLabel = 1;     ///< bar-number label (and shaded group) every N bars
    bool showBarLines = true; ///< a line on every bar (otherwise only every barsPerLabel bars)
    bool showBeats = false;   ///< a line on every beat
    double subStep = 0.0;     ///< sub-beat grid step in beats (0 = none)
    bool labelBeats = false;  ///< ruler labels beats as bar.beat

    static GridLevels compute(const TimelineZoom& zoom, int beatsPerBar, double gridDivisionBeats)
    {
        GridLevels l;
        l.beatsPerBar = juce::jmax(1, beatsPerBar);
        const auto ppb = zoom.getPixelsPerBeat();
        const auto barPx = ppb * l.beatsPerBar;

        // Bar numbers at least ~40 px apart, in power-of-two groups like Ableton.
        while (barPx * l.barsPerLabel < 40.0 && l.barsPerLabel < (1 << 20))
            l.barsPerLabel *= 2;

        l.showBarLines = barPx >= 6.0;
        l.showBeats = ppb >= 8.0;
        l.labelBeats = ppb >= 44.0;

        // Sub-beat lines follow the editor grid when it's finer than a beat and they're visible.
        if (gridDivisionBeats > 0.0 && gridDivisionBeats < 1.0 && gridDivisionBeats * ppb >= 7.0)
            l.subStep = gridDivisionBeats;
        return l;
    }
};

} // namespace gedit::ui
