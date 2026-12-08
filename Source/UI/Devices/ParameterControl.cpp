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

#include "UI/Devices/ParameterControl.h"

#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr int maxChoices = 12;
constexpr int maxSegments = 3;

int stepsOf(const dsp::Parameter& p)
{
    const auto& range = p.getRange();
    if (range.interval < 1.0f)
        return 0;
    return static_cast<int>(std::round((range.end - range.start) / range.interval)) + 1;
}

float stepValue(const dsp::Parameter& p, int index)
{
    const auto& range = p.getRange();
    return range.start + static_cast<float>(index) * range.interval;
}

/** True if the text names something ("Low Shelf") rather than being a number with a unit ("3 dB"). */
bool isName(const juce::String& text, const juce::String& unit)
{
    const auto withoutUnit = unit.isEmpty() ? text : text.replace(unit, "");
    return withoutUnit.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")
        .removeCharacters("infINF")
        .isNotEmpty();
}
} // namespace

ParameterControl::Kind ParameterControl::kindOf(const dsp::Parameter& p)
{
    const auto steps = stepsOf(p);
    if (steps == 2 && juce::approximatelyEqual(p.getRange().start, 0.0f))
        return Kind::toggle;
    if (steps >= 2 && steps <= maxChoices && isName(p.toText(stepValue(p, 0)), p.getUnit()))
        return Kind::choice;
    return Kind::knob;
}

ParameterControl::ParameterControl(dsp::Parameter& p)
    : parameter(p),
      kind(kindOf(p)),
      toggle(p.getName(), theme::devicePowerOn)
{
    const auto tip = makeTooltip();
    switch (kind)
    {
        case Kind::knob:
        {
            knob.setRange(0.0, 1.0);
            knob.setDoubleClickReturnValue(true, static_cast<double>(p.getRange().convertTo0to1(p.getDefaultValue())));
            knob.setPopupDisplayEnabled(true, true, nullptr);
            knob.setColour(juce::Slider::rotarySliderFillColourId, theme::deviceKnobValue);
            knob.setColour(juce::Slider::rotarySliderOutlineColourId, theme::deviceKnobTrack);
            knob.textFromValueFunction = [this](double normalised)
            { return parameter.toText(parameter.getRange().convertFrom0to1(static_cast<float>(normalised))); };
            knob.valueFromTextFunction = [this](const juce::String& text)
            { return static_cast<double>(parameter.getRange().convertTo0to1(parameter.fromText(text))); };
            knob.onDragStart = [this]
            {
                if (onGestureStart)
                    onGestureStart();
            };
            knob.onDragEnd = [this]
            {
                if (onGestureEnd)
                    onGestureEnd();
            };
            knob.onValueChange = [this]
            {
                if (!updating)
                    changeTo(parameter.getRange().convertFrom0to1(static_cast<float>(knob.getValue())));
            };
            knob.setTooltip(tip);
            knob.setWantsKeyboardFocus(false);
            addAndMakeVisible(knob);
            break;
        }
        case Kind::toggle:
            toggle.setClickingTogglesState(false);
            toggle.onClick = [this]
            {
                if (onGestureStart)
                    onGestureStart();
                changeTo(parameter.getValue() > 0.5f ? parameter.getRange().start : parameter.getRange().end);
                if (onGestureEnd)
                    onGestureEnd();
            };
            toggle.setTooltip(tip);
            toggle.setWantsKeyboardFocus(false);
            addAndMakeVisible(toggle);
            break;
        case Kind::choice:
            numSteps = stepsOf(p);
            if (numSteps <= maxSegments)
            {
                for (int i = 0; i < numSteps; ++i)
                {
                    auto* button = segments.add(new juce::TextButton(p.toText(stepValue(p, i))));
                    button->setClickingTogglesState(false);
                    button->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) |
                                              (i < numSteps - 1 ? juce::Button::ConnectedOnRight : 0));
                    button->setColour(juce::TextButton::buttonOnColourId, theme::accent);
                    button->setColour(juce::TextButton::textColourOnId, theme::textOnAccent);
                    button->setTooltip(tip);
                    button->setWantsKeyboardFocus(false);
                    button->onClick = [this, i]
                    {
                        if (onGestureStart)
                            onGestureStart();
                        changeTo(stepValue(parameter, i));
                        if (onGestureEnd)
                            onGestureEnd();
                    };
                    addAndMakeVisible(button);
                }
            }
            else
            {
                for (int i = 0; i < numSteps; ++i)
                    combo.addItem(p.toText(stepValue(p, i)), i + 1);
                combo.onChange = [this]
                {
                    if (updating || combo.getSelectedId() <= 0)
                        return;
                    if (onGestureStart)
                        onGestureStart();
                    changeTo(stepValue(parameter, combo.getSelectedId() - 1));
                    if (onGestureEnd)
                        onGestureEnd();
                };
                combo.setTooltip(tip);
                combo.setWantsKeyboardFocus(false);
                addAndMakeVisible(combo);
            }
            break;
    }
    refresh();
}

juce::String ParameterControl::makeTooltip() const
{
    const auto& range = parameter.getRange();
    const auto name = parameter.getName();
    switch (kind)
    {
        case Kind::toggle: return name + ": switch on or off.";
        case Kind::choice:
            return name + ": choose one (default " + parameter.toText(parameter.getDefaultValue()) + ").";
        case Kind::knob: break;
    }
    return name + ": " + parameter.toText(range.start) + " to " + parameter.toText(range.end) + " (default " +
           parameter.toText(parameter.getDefaultValue()) +
           "). Drag to change, Shift-drag for fine steps, "
           "double-click to reset.";
}

void ParameterControl::refresh()
{
    const juce::ScopedValueSetter<bool> guard(updating, true);
    const auto value = parameter.getValue();
    valueText = parameter.toText(value);
    switch (kind)
    {
        case Kind::knob:
            knob.setValue(static_cast<double>(parameter.getNormalisedValue()), juce::dontSendNotification);
            break;
        case Kind::toggle: toggle.setToggleState(value > 0.5f, juce::dontSendNotification); break;
        case Kind::choice:
        {
            const auto& range = parameter.getRange();
            const auto index = juce::roundToInt((value - range.start) / juce::jmax(1.0e-6f, range.interval));
            for (int i = 0; i < segments.size(); ++i)
                segments[i]->setToggleState(i == index, juce::dontSendNotification);
            if (segments.isEmpty())
                combo.setSelectedId(index + 1, juce::dontSendNotification);
            break;
        }
    }
    repaint();
}

void ParameterControl::changeTo(float plainValue)
{
    parameter.setValue(plainValue);
    refresh();
    if (onChange)
        onChange();
}

int ParameterControl::getPreferredWidth() const noexcept
{
    if (kind == Kind::choice && !segments.isEmpty())
        return juce::jmax(theme::deviceControlColumnWidth * 2, 40 * segments.size());
    if (kind == Kind::choice)
        return theme::deviceControlColumnWidth * 2;
    return theme::deviceControlColumnWidth;
}

int ParameterControl::getPreferredHeight() const noexcept
{
    switch (kind)
    {
        case Kind::knob: return theme::deviceKnobSize + 2 * theme::deviceKnobLabelHeight;
        case Kind::toggle: return theme::deviceToggleHeight + 4;
        case Kind::choice: return theme::deviceChoiceHeight + theme::deviceKnobLabelHeight + 2;
    }
    return theme::deviceKnobSize;
}

void ParameterControl::resized()
{
    auto area = getLocalBounds();
    switch (kind)
    {
        case Kind::knob:
        {
            area.removeFromTop(theme::deviceKnobLabelHeight);    // the name, painted
            area.removeFromBottom(theme::deviceKnobLabelHeight); // the value, painted
            knob.setBounds(area.withSizeKeepingCentre(juce::jmin(area.getWidth(), theme::deviceKnobSize),
                                                      juce::jmin(area.getHeight(), theme::deviceKnobSize)));
            break;
        }
        case Kind::toggle:
            toggle.setBounds(area.withSizeKeepingCentre(area.getWidth(), theme::deviceToggleHeight));
            break;
        case Kind::choice:
        {
            area.removeFromTop(theme::deviceKnobLabelHeight);
            auto row = area.removeFromTop(theme::deviceChoiceHeight);
            if (segments.isEmpty())
                combo.setBounds(row);
            else
            {
                const auto width = row.getWidth() / juce::jmax(1, segments.size());
                for (auto* button : segments)
                    button->setBounds(row.removeFromLeft(width));
            }
            break;
        }
    }
}

void ParameterControl::paint(juce::Graphics& g)
{
    if (kind == Kind::toggle)
        return;

    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::deviceLabelFontHeight));
    g.drawFittedText(parameter.getName(), getLocalBounds().removeFromTop(theme::deviceKnobLabelHeight),
                     juce::Justification::centred, 1, 0.8f);

    if (kind == Kind::knob)
    {
        g.setColour(theme::text);
        g.drawFittedText(valueText, getLocalBounds().removeFromBottom(theme::deviceKnobLabelHeight),
                         juce::Justification::centred, 1, 0.8f);
    }
}

} // namespace gedit::ui
