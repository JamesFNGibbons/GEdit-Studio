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

#include "TimeField.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr double sixteenthBeats = 0.25;
} // namespace

TimeField::TimeField(Mode m) : mode(m)
{
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    if (mode == Mode::length)
        minValue = sixteenthBeats;
}

void TimeField::setBeatsPerBar(int beats)
{
    beats = juce::jmax(1, beats);
    if (beats != beatsPerBar)
    {
        beatsPerBar = beats;
        repaint();
    }
}

void TimeField::setRange(double minBeats, double maxBeats)
{
    minValue = minBeats;
    maxValue = juce::jmax(minBeats, maxBeats);
    setValueBeats(value);
}

void TimeField::setValueBeats(double beats)
{
    beats = juce::jlimit(minValue, maxValue, beats);
    if (!juce::approximatelyEqual(beats, value))
    {
        value = beats;
        repaint();
    }
}

void TimeField::setFromUser(double beats)
{
    const auto before = value;
    setValueBeats(beats);
    if (!juce::approximatelyEqual(before, value) && onValueChange)
        onValueChange(value);
}

juce::String TimeField::format(double beats) const
{
    // Nudge up slightly so values that are a hair under a boundary (float noise) don't show one
    // sixteenth early.
    const auto total = juce::jmax(0.0, beats) + 1.0e-6;
    const auto bar = std::floor(total / beatsPerBar);
    const auto inBar = total - bar * beatsPerBar;
    const auto beat = std::floor(inBar);
    const auto sixteenth = std::floor((inBar - beat) / sixteenthBeats);

    const int offset = mode == Mode::position ? 1 : 0;
    return juce::String(static_cast<int>(bar) + offset).paddedLeft(' ', 3) + ". " +
           juce::String(static_cast<int>(beat) + offset) + ". " + juce::String(static_cast<int>(sixteenth) + offset);
}

double TimeField::parse(const juce::String& text) const
{
    auto parts = juce::StringArray::fromTokens(text.trim(), ".:, ", "");
    parts.removeEmptyStrings();

    const double offset = mode == Mode::position ? 1.0 : 0.0;
    auto part = [&](int index) { return index < parts.size() ? parts[index].getDoubleValue() : offset; };

    return (part(0) - offset) * beatsPerBar + (part(1) - offset) + (part(2) - offset) * sixteenthBeats;
}

void TimeField::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(dragging || hasKeyboardFocus(false) ? theme::controlHover : theme::control);
    g.fillRoundedRectangle(r, theme::cornerRadius);
    g.setColour(theme::outline);
    g.drawRoundedRectangle(r, theme::cornerRadius, 1.0f);

    if (editor == nullptr)
    {
        g.setColour(isEnabled() ? theme::text : theme::textDim);
        g.setFont(theme::monoFont(12.0f));
        g.drawFittedText(format(value), getLocalBounds().reduced(3, 0), juce::Justification::centred, 1);
    }
}

void TimeField::resized()
{
    if (editor != nullptr)
        editor->setBounds(getLocalBounds());
}

void TimeField::mouseDown(const juce::MouseEvent& e)
{
    valueAtDragStart = value;
    dragOriginY = e.getMouseDownY();
    fineDrag = e.mods.isShiftDown();
    dragging = false;
}

void TimeField::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging)
    {
        if (e.getDistanceFromDragStartY() == 0)
            return;
        dragging = true;
        if (onDragStart)
            onDragStart();
        repaint();
    }

    // Switching Shift mid-drag re-bases the drag so the value doesn't jump.
    if (e.mods.isShiftDown() != fineDrag)
    {
        fineDrag = e.mods.isShiftDown();
        valueAtDragStart = value;
        dragOriginY = e.y;
    }

    const auto step = fineDrag ? sixteenthBeats : dragStep;
    const auto steps = (dragOriginY - e.y) / pixelsPerStep; // up = larger
    setFromUser(valueAtDragStart + steps * step);
}

void TimeField::mouseUp(const juce::MouseEvent&)
{
    if (dragging)
    {
        dragging = false;
        repaint();
        if (onDragEnd)
            onDragEnd();
    }
}

void TimeField::mouseDoubleClick(const juce::MouseEvent&) { showEditor(); }

bool TimeField::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::upKey)
    {
        setFromUser(value + dragStep);
        return true;
    }
    if (key == juce::KeyPress::downKey)
    {
        setFromUser(value - dragStep);
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        showEditor();
        return true;
    }
    return false;
}

void TimeField::showEditor()
{
    if (editor != nullptr)
        return;

    editor = std::make_unique<juce::TextEditor>();
    editor->setFont(theme::monoFont(12.0f));
    editor->setJustification(juce::Justification::centred);
    editor->setColour(juce::TextEditor::backgroundColourId, theme::background);
    editor->setColour(juce::TextEditor::textColourId, theme::text);
    editor->setColour(juce::TextEditor::outlineColourId, theme::accent);
    editor->setColour(juce::TextEditor::focusedOutlineColourId, theme::accent);
    editor->setText(format(value).trim(), false);
    editor->selectAll();
    editor->onReturnKey = [this] { hideEditor(true); };
    editor->onEscapeKey = [this] { hideEditor(false); };
    editor->onFocusLost = [this] { hideEditor(true); };
    addAndMakeVisible(*editor);
    editor->setBounds(getLocalBounds());
    editor->grabKeyboardFocus();
    repaint();
}

void TimeField::hideEditor(bool commit)
{
    if (editor == nullptr)
        return;

    // Move the editor out of the member first so callbacks fired below can't re-enter on it,
    // and delete it asynchronously because we may be inside one of its own callbacks.
    auto ed = std::move(editor);
    const auto text = ed->getText();
    ed->onFocusLost = nullptr;
    removeChildComponent(ed.get());
    juce::MessageManager::callAsync([e = std::shared_ptr<juce::TextEditor>(std::move(ed))] {});

    if (commit && text.trim().isNotEmpty())
        setFromUser(parse(text));

    repaint();
}

} // namespace gedit::ui
