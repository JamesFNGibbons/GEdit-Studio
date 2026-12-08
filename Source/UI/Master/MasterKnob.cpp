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

#include "UI/Master/MasterKnob.h"

#include "DSP/Framework/Parameter.h"
#include "UI/Theme.h"

#include <cmath>
#include <numbers>

namespace gedit::ui
{

namespace
{
constexpr float pixelsForFullRange = 200.0f;
constexpr float fineFactor = 0.2f;
constexpr float wheelStep = 0.5f; // of the range per unit of wheel delta
constexpr int wheelGestureMs = 400;
constexpr float startAngle = -0.75f * std::numbers::pi_v<float>;
constexpr float endAngle = 0.75f * std::numbers::pi_v<float>;
constexpr float arcThickness = 3.0f;
} // namespace

MasterKnob::MasterKnob(dsp::Parameter& p, const juce::String& text)
    : parameter(p),
      label(text),
      arcColour(theme::masterKnobArc)
{
    const auto& range = p.getRange();
    setTooltip(p.getName() + ": " + p.toText(range.start) + " to " + p.toText(range.end) + " (default " +
               p.toText(p.getDefaultValue()) +
               "). Drag up or down (Shift for fine steps) or turn the wheel; "
               "double-click to reset.");
    setWantsKeyboardFocus(false);
    refresh();
}

MasterKnob::~MasterKnob()
{
    stopTimer();
    if ((wheelGesture || dragging) && onGestureEnd)
        onGestureEnd();
}

void MasterKnob::refresh()
{
    valueText = parameter.getText();
    repaint();
}

void MasterKnob::setArcColour(juce::Colour colour)
{
    arcColour = colour;
    repaint();
}

float MasterKnob::positionAfterDrag(float start, float pixelsUp, bool fine) noexcept
{
    const auto delta = pixelsUp / pixelsForFullRange * (fine ? fineFactor : 1.0f);
    return juce::jlimit(0.0f, 1.0f, start + delta);
}

int MasterKnob::getPreferredWidth() noexcept { return theme::masterKnobColumnWidth; }

int MasterKnob::getPreferredHeight() noexcept { return theme::masterKnobSize + 2 * theme::masterKnobLabelHeight + 2; }

void MasterKnob::setPosition(float normalised)
{
    const auto before = parameter.getValue();
    parameter.setNormalisedValue(normalised);
    if (juce::approximatelyEqual(before, parameter.getValue()))
        return;
    refresh();
    if (onChange)
        onChange();
}

void MasterKnob::paint(juce::Graphics& g)
{
    const auto alpha = isEnabled() ? 1.0f : theme::masterControlsDisabledAlpha;
    auto area = getLocalBounds();

    g.setFont(theme::font(theme::masterKnobLabelFontHeight));
    g.setColour(theme::masterKnobLabel.withMultipliedAlpha(alpha));
    g.drawFittedText(label, area.removeFromTop(theme::masterKnobLabelHeight), juce::Justification::centred, 1, 0.8f);

    auto valueArea = area.removeFromBottom(theme::masterKnobLabelHeight);
    g.setFont(theme::monoFont(theme::masterKnobValueFontHeight));
    g.setColour(theme::masterKnobValue.withMultipliedAlpha(alpha));
    g.drawFittedText(valueText, valueArea, juce::Justification::centred, 1, 0.75f);

    const auto size = static_cast<float>(juce::jmin(area.getWidth(), area.getHeight(), theme::masterKnobSize));
    const auto knob = area.toFloat().withSizeKeepingCentre(size, size);
    const auto centre = knob.getCentre();
    const auto radius = size * 0.5f - arcThickness * 0.5f;

    // The track and the value arc.
    const auto& range = parameter.getRange();
    const auto position = parameter.getNormalisedValue();
    const auto zero = range.start < 0.0f && range.end > 0.0f ? range.convertTo0to1(0.0f) : 0.0f;
    const auto angleFor = [](float proportion) { return startAngle + proportion * (endAngle - startAngle); };

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
    g.setColour(theme::masterKnobTrack.withMultipliedAlpha(alpha));
    g.strokePath(track,
                 juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (std::abs(position - zero) > 0.001f)
    {
        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, angleFor(juce::jmin(zero, position)),
                          angleFor(juce::jmax(zero, position)), true);
        g.setColour(arcColour.withMultipliedAlpha(alpha));
        g.strokePath(arc,
                     juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The body and its pointer.
    const auto bodyRadius = radius - arcThickness - 1.5f;
    const auto body = juce::Rectangle<float>(bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre(centre);
    g.setColour(theme::masterKnobBody.withMultipliedAlpha(alpha));
    g.fillEllipse(body);
    g.setColour(theme::masterKnobBodyEdge.withMultipliedAlpha(alpha));
    g.drawEllipse(body, 1.0f);

    const auto angle = angleFor(position);
    const auto inner = centre.getPointOnCircumference(bodyRadius * 0.25f, angle);
    const auto outer = centre.getPointOnCircumference(bodyRadius * 0.85f, angle);
    g.setColour(theme::masterKnobPointer.withMultipliedAlpha(alpha));
    g.drawLine({inner, outer}, 2.0f);
}

void MasterKnob::mouseDown(const juce::MouseEvent&)
{
    if (!isEnabled())
        return;
    dragStart = parameter.getNormalisedValue();
    dragging = true;
    if (onGestureStart)
        onGestureStart();
}

void MasterKnob::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging)
        return;
    setPosition(positionAfterDrag(dragStart, static_cast<float>(-e.getDistanceFromDragStartY()), e.mods.isShiftDown()));
}

void MasterKnob::mouseUp(const juce::MouseEvent&)
{
    if (!dragging)
        return;
    dragging = false;
    if (onGestureEnd)
        onGestureEnd();
}

void MasterKnob::mouseDoubleClick(const juce::MouseEvent&)
{
    if (!isEnabled())
        return;
    if (onGestureStart)
        onGestureStart();
    setPosition(parameter.getRange().convertTo0to1(parameter.getDefaultValue()));
    if (onGestureEnd)
        onGestureEnd();
}

void MasterKnob::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!isEnabled() || dragging)
    {
        Component::mouseWheelMove(e, wheel);
        return;
    }
    if (!wheelGesture)
    {
        wheelGesture = true;
        if (onGestureStart)
            onGestureStart();
    }
    const auto delta =
        (wheel.isReversed ? -wheel.deltaY : wheel.deltaY) * wheelStep * (e.mods.isShiftDown() ? fineFactor : 1.0f);
    setPosition(juce::jlimit(0.0f, 1.0f, parameter.getNormalisedValue() + delta));
    startTimer(wheelGestureMs);
}

void MasterKnob::timerCallback()
{
    stopTimer();
    if (wheelGesture)
    {
        wheelGesture = false;
        if (onGestureEnd)
            onGestureEnd();
    }
}

} // namespace gedit::ui
