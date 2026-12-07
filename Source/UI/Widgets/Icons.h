#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Small vector icons for transport and toggle buttons, drawn as juce::Path in a unit square
    (0..1 on both axes). Callers scale them into place, e.g. with Path::getTransformToScaleToFit,
    and fill them. Outline-style icons are pre-stroked so every icon can simply be filled. */
namespace gedit::icons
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

/** Fill `icon` centred inside `area`, preserving its proportions. */
inline void draw(juce::Graphics& g, const juce::Path& icon, juce::Rectangle<float> area)
{
    if (icon.isEmpty() || area.isEmpty())
        return;
    g.fillPath(icon, icon.getTransformToScaleToFit(area, true));
}

} // namespace gedit::icons
