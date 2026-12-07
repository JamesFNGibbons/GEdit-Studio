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

#include "UI/Widgets/KeyChip.h"

#include "DSP/Analysis/MusicalKey.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
dsp::analysis::MusicalKey toMusicalKey(const model::SourceKey& key) { return {key.tonic, key.isMinor}; }
} // namespace

KeyChip::KeyChip(Style s) : style(s) { setVisible(false); }

juce::String KeyChip::getLabel(const model::SourceKey& key, Style style)
{
    const auto musical = toMusicalKey(key);
    if (style == Style::compact)
        return musical.getCamelot();
    // "A minor" -> "A min", next to the Camelot code. ASCII accidentals ("Eb"): the UI font has no flat sign.
    const auto tonic =
        musical.getName(dsp::analysis::MusicalKey::Accidentals::ascii).upToFirstOccurrenceOf(" ", false, false);
    return tonic + (key.isMinor ? " min" : " maj") + juce::String::fromUTF8(" \xc2\xb7 ") + musical.getCamelot();
}

juce::String KeyChip::getTooltip(const model::SourceKey& key, double confidence)
{
    const auto musical = toMusicalKey(key);
    const auto percent = juce::roundToInt(juce::jlimit(0.0, 1.0, confidence) * 100.0);
    juce::String tip;
    tip << "Detected key: " << musical.getName() << " (Camelot " << musical.getCamelot() << "), confidence " << percent
        << "%.";
    if (confidence < lowConfidence)
        tip << " Low confidence: treat the key as a guess.";
    tip << " Camelot numbers the keys round a wheel: tracks mix smoothly with the same code, one number up or "
           "down (7A, 8A, 9A), or the same number with A and B swapped (8A, 8B).";
    return tip;
}

void KeyChip::setKey(std::optional<model::SourceKey> newKey, double newConfidence)
{
    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    if (newKey == key && newConfidence == confidence)
        return;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE

    key = newKey;
    confidence = newConfidence;
    label = key ? getLabel(*key, style) : juce::String();
    setTooltip(key ? getTooltip(*key, confidence) : juce::String());
    setVisible(key.has_value());
    repaint();
}

int KeyChip::getPreferredWidth() const
{
    if (!key)
        return 0;
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(theme::font(theme::keyChipFontHeight, true), label, 0.0f, 0.0f);
    const auto textWidth = static_cast<int>(std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth()));
    return theme::keyChipPadding * 2 + theme::keyChipDotSize + 4 + textWidth;
}

void KeyChip::paint(juce::Graphics& g)
{
    if (!key)
        return;

    const bool dim = confidence < lowConfidence;
    const auto alpha = dim ? theme::keyChipDimAlpha : 1.0f;
    auto r = getLocalBounds().toFloat();

    g.setColour(theme::control.withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(r, r.getHeight() * 0.5f);

    r.removeFromLeft(static_cast<float>(theme::keyChipPadding));
    const auto dot = r.removeFromLeft(static_cast<float>(theme::keyChipDotSize))
                         .withSizeKeepingCentre(static_cast<float>(theme::keyChipDotSize),
                                                static_cast<float>(theme::keyChipDotSize));
    g.setColour(theme::camelotColour(toMusicalKey(*key).getCamelotNumber()).withMultipliedAlpha(alpha));
    g.fillEllipse(dot);
    r.removeFromLeft(4.0f);

    g.setColour(dim ? theme::textDim : theme::text);
    g.setFont(theme::font(theme::keyChipFontHeight, true));
    g.drawText(label, r, juce::Justification::centredLeft, false);
}

// The chip is only a display: clicks and drags belong to whatever it sits on.
void KeyChip::mouseDown(const juce::MouseEvent& e)
{
    if (auto* parent = getParentComponent())
        parent->mouseDown(e.getEventRelativeTo(parent));
}

void KeyChip::mouseDrag(const juce::MouseEvent& e)
{
    if (auto* parent = getParentComponent())
        parent->mouseDrag(e.getEventRelativeTo(parent));
}

void KeyChip::mouseUp(const juce::MouseEvent& e)
{
    if (auto* parent = getParentComponent())
        parent->mouseUp(e.getEventRelativeTo(parent));
}

void KeyChip::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (auto* parent = getParentComponent())
        parent->mouseDoubleClick(e.getEventRelativeTo(parent));
}

} // namespace gedit::ui
