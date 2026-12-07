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

#include "UI/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::ui
{

/** Paints a circular progress ring centred in `area` (the largest circle that fits): a faint full
    track with an arc from 12 o'clock clockwise for `progress` 0..1, with round ends. Message thread. */
inline void drawProgressRing(juce::Graphics& g, juce::Rectangle<float> area, float progress, float thickness,
                             juce::Colour fill, juce::Colour track = theme::progressTrack)
{
    const auto size = juce::jmin(area.getWidth(), area.getHeight()) - thickness;
    if (size <= 0.0f)
        return;
    const auto circle = area.withSizeKeepingCentre(size, size);
    const juce::PathStrokeType stroke(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path background;
    background.addEllipse(circle);
    g.setColour(track);
    g.strokePath(background, stroke);

    const auto amount = juce::jlimit(0.0f, 1.0f, progress);
    if (amount <= 0.0f)
        return;
    juce::Path arc;
    const auto radius = size * 0.5f;
    arc.addCentredArc(circle.getCentreX(), circle.getCentreY(), radius, radius, 0.0f, 0.0f,
                      juce::MathConstants<float>::twoPi * amount, true);
    g.setColour(fill);
    g.strokePath(arc, stroke);
}

/** A tick mark inside `area`, stroked with `thickness`. Message thread. */
inline void drawTick(juce::Graphics& g, juce::Rectangle<float> area, float thickness, juce::Colour colour)
{
    juce::Path tick;
    tick.startNewSubPath(area.getRelativePoint(0.0f, 0.55f));
    tick.lineTo(area.getRelativePoint(0.36f, 0.9f));
    tick.lineTo(area.getRelativePoint(1.0f, 0.12f));
    g.setColour(colour);
    g.strokePath(tick, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace gedit::ui
