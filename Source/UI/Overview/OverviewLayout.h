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

#include <cmath>

namespace gedit::ui
{

/** The overview strip's geometry: maps timeline beats to x across the strip's width (the whole
    timeline, or the arrangement's view given by viewStart and viewLength), and
    decides which beat, bar and phrase lines to draw so the grid never gets denser than the strip
    can show. Pure maths, header-only so it is unit-tested without a window. A plain value; any
    thread. */
struct OverviewLayout
{
    /** Line weights, faintest first. Phrase lines mark every 4, 8 and 16 bars, as DJs count. */
    enum class Line
    {
        none,
        beat,
        bar,
        phrase4,
        phrase8,
        phrase16
    };

    double totalBeats = 0.0; ///< the whole timeline, from beat 0 (bar 1) to here
    double width = 0.0;      ///< px
    int beatsPerBar = 4;
    double viewStart = 0.0;  ///< beat at x = 0 when following a view
    double viewLength = 0.0; ///< beats across the width; 0 shows the whole timeline

    bool isEmpty() const noexcept { return totalBeats <= 0.0 || width <= 0.0; }
    bool hasView() const noexcept { return viewLength > 0.0; }
    /** The beats across the width: the view's, which may run past either end of the timeline. */
    double getShownBeats() const noexcept { return hasView() ? viewLength : totalBeats; }
    double getShownStart() const noexcept { return hasView() ? viewStart : 0.0; }
    /** True if less than the whole timeline is shown. */
    bool isZoomed() const noexcept { return hasView() && viewLength < totalBeats; }
    double getPixelsPerBeat() const noexcept { return isEmpty() ? 0.0 : width / getShownBeats(); }
    double beatToX(double beat) const noexcept { return (beat - getShownStart()) * getPixelsPerBeat(); }
    /** The beat at `x`, limited to the timeline. */
    double xToBeat(double x) const noexcept
    {
        return isEmpty() ? 0.0 : juce::jlimit(0.0, totalBeats, getShownStart() + x / getPixelsPerBeat());
    }

    /** Lines closer than this (px) are thinned out. */
    static constexpr double minLineSpacing = 5.0;

    /** Bars between drawn bar lines: 1, or the smallest of 4, 8, 16, 32... that keeps them at least
        minLineSpacing apart (so the lines that remain always fall on phrases). */
    int getBarStep() const noexcept
    {
        const auto barPx = getPixelsPerBeat() * juce::jmax(1, beatsPerBar);
        if (barPx <= 0.0)
            return 0;
        if (barPx >= minLineSpacing)
            return 1;
        int step = 4;
        while (barPx * step < minLineSpacing && step < (1 << 24))
            step *= 2;
        return step;
    }

    /** True if every beat gets a line. */
    bool showsBeats() const noexcept { return getPixelsPerBeat() >= minLineSpacing; }

    /** How strongly to draw the line on `beatIndex` (beat 0 = bar 1), before thinning. */
    static Line lineAt(juce::int64 beatIndex, int beatsPerBar) noexcept
    {
        beatsPerBar = juce::jmax(1, beatsPerBar);
        if (beatIndex % beatsPerBar != 0)
            return Line::beat;
        const auto bar = beatIndex / beatsPerBar;
        if (bar % 16 == 0)
            return Line::phrase16;
        if (bar % 8 == 0)
            return Line::phrase8;
        if (bar % 4 == 0)
            return Line::phrase4;
        return Line::bar;
    }

    /** The line to draw on `beatIndex` at this zoom: lineAt(), or Line::none where it is thinned
        out. */
    Line visibleLineAt(juce::int64 beatIndex) const noexcept
    {
        const auto line = lineAt(beatIndex, beatsPerBar);
        if (line == Line::beat)
            return showsBeats() ? line : Line::none;
        const auto step = getBarStep();
        const auto bar = beatIndex / juce::jmax(1, beatsPerBar);
        return step > 0 && bar % step == 0 ? line : Line::none;
    }

    /** The timeline shown for an arrangement ending at `endBeats`: rounded up to a whole bar, at
        least one bar. */
    static double totalBeatsFor(double endBeats, int beatsPerBar) noexcept
    {
        const auto bar = static_cast<double>(juce::jmax(1, beatsPerBar));
        return juce::jmax(bar, std::ceil(endBeats / bar - 1.0e-9) * bar);
    }
};

} // namespace gedit::ui
