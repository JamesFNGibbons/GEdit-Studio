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

/** Small vector icons for transport and toggle buttons, drawn as juce::Path in a unit square
    (0..1 on both axes). Callers scale them into place, e.g. with Path::getTransformToScaleToFit,
    and fill them. Outline-style icons are pre-stroked so every icon can simply be filled. */
namespace gedit::ui::icons
{

/** Right-pointing triangle. */
inline juce::Path play()
{
    juce::Path p;
    p.addTriangle(0.1f, 0.0f, 0.1f, 1.0f, 0.95f, 0.5f);
    return p;
}

/** Solid square. */
inline juce::Path stop()
{
    juce::Path p;
    p.addRectangle(0.0f, 0.0f, 1.0f, 1.0f);
    return p;
}

/** Two arrows chasing each other round a rounded rectangle. */
inline juce::Path loop()
{
    // A rounded rectangle split into two open halves, each ending in an arrow head, so the
    // icon reads as "go round again".
    juce::Path p;
    juce::PathStrokeType stroke(0.13f, juce::PathStrokeType::curved, juce::PathStrokeType::butt);

    // Upper half: from the top-left gap round to the bottom-right.
    juce::Path upper;
    upper.startNewSubPath(0.38f, 0.15f);
    upper.lineTo(0.80f, 0.15f);
    upper.quadraticTo(1.0f, 0.15f, 1.0f, 0.35f);
    upper.lineTo(1.0f, 0.55f);
    stroke.createStrokedPath(p, upper);

    juce::Path lowerHalf;
    lowerHalf.startNewSubPath(0.62f, 0.85f);
    lowerHalf.lineTo(0.20f, 0.85f);
    lowerHalf.quadraticTo(0.0f, 0.85f, 0.0f, 0.65f);
    lowerHalf.lineTo(0.0f, 0.45f);
    juce::Path strokedLower;
    stroke.createStrokedPath(strokedLower, lowerHalf);
    p.addPath(strokedLower);

    // Arrow heads: one pointing left at the top gap, one pointing right at the bottom gap.
    p.addTriangle(0.18f, 0.15f, 0.42f, 0.0f, 0.42f, 0.30f);
    p.addTriangle(0.82f, 0.85f, 0.58f, 0.70f, 0.58f, 1.0f);
    return p;
}

/** Metronome: a trapezoid body with a swinging arm. */
inline juce::Path metronome()
{
    juce::Path body;
    body.startNewSubPath(0.36f, 0.0f);
    body.lineTo(0.64f, 0.0f);
    body.lineTo(0.90f, 1.0f);
    body.lineTo(0.10f, 1.0f);
    body.closeSubPath();

    juce::Path p;
    juce::PathStrokeType(0.11f, juce::PathStrokeType::mitered).createStrokedPath(p, body);

    juce::Path arm;
    arm.startNewSubPath(0.50f, 0.78f);
    arm.lineTo(0.88f, 0.12f);
    juce::Path strokedArm;
    juce::PathStrokeType(0.11f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
        .createStrokedPath(strokedArm, arm);
    p.addPath(strokedArm);

    // Base plate across the bottom of the body.
    p.addRectangle(0.10f, 0.80f, 0.80f, 0.20f);
    return p;
}

/** Speaker: a small box and cone with two sound waves (audio settings). */
inline juce::Path speaker()
{
    juce::Path p;
    p.startNewSubPath(0.05f, 0.36f);
    p.lineTo(0.25f, 0.36f);
    p.lineTo(0.50f, 0.12f);
    p.lineTo(0.50f, 0.88f);
    p.lineTo(0.25f, 0.64f);
    p.lineTo(0.05f, 0.64f);
    p.closeSubPath();

    juce::Path waves;
    waves.addCentredArc(0.52f, 0.5f, 0.18f, 0.18f, 0.0f, 0.75f, 2.39f, true);
    waves.addCentredArc(0.52f, 0.5f, 0.36f, 0.36f, 0.0f, 0.75f, 2.39f, true);
    juce::Path stroked;
    juce::PathStrokeType(0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
        .createStrokedPath(stroked, waves);
    p.addPath(stroked);
    return p;
}

/** Three sliders with knobs at different heights (general settings). */
inline juce::Path sliders()
{
    juce::Path p;
    const float xs[] = {0.18f, 0.5f, 0.82f};
    const float knobs[] = {0.32f, 0.68f, 0.45f};
    for (size_t i = 0; i < 3; ++i)
    {
        p.addRectangle(xs[i] - 0.035f, 0.05f, 0.07f, 0.9f);
        p.addEllipse(xs[i] - 0.12f, knobs[i] - 0.12f, 0.24f, 0.24f);
    }
    return p;
}

/** Three stacked layers, like a stack of model weights (Settings > Models). */
inline juce::Path layers()
{
    juce::Path p;
    auto addLayer = [&p](float y, bool filled)
    {
        juce::Path diamond;
        diamond.startNewSubPath(0.5f, y);
        diamond.lineTo(1.0f, y + 0.22f);
        diamond.lineTo(0.5f, y + 0.44f);
        diamond.lineTo(0.0f, y + 0.22f);
        diamond.closeSubPath();
        if (filled)
            p.addPath(diamond);
        else
        {
            juce::Path stroked;
            juce::PathStrokeType(0.08f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
                .createStrokedPath(stroked, diamond);
            p.addPath(stroked);
        }
    };
    addLayer(0.56f, false);
    addLayer(0.33f, false);
    addLayer(0.06f, true);
    return p;
}

/** The icon called `name` ("speaker", "sliders", "layers"), or an empty path for an unknown name. Settings
    pages name their sidebar icon this way; add new icons here. */
inline juce::Path byName(const juce::String& name)
{
    if (name == "speaker")
        return speaker();
    if (name == "sliders")
        return sliders();
    if (name == "layers")
        return layers();
    return {};
}

/** Fill `icon` centred inside `area`, preserving its proportions. */
inline void draw(juce::Graphics& g, const juce::Path& icon, juce::Rectangle<float> area)
{
    if (icon.isEmpty() || area.isEmpty())
        return;
    g.fillPath(icon, icon.getTransformToScaleToFit(area, true));
}

} // namespace gedit::ui::icons
