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

#include "BrowserWidgets.h"
#include "UI/Theme.h"

namespace gedit::ui::browser
{

//==============================================================================================
PreviewButton::PreviewButton() : juce::Button("Preview")
{
    setClickingTogglesState(true);
    setTooltip("Preview: play files as you select them");
    setWantsKeyboardFocus(false);
}

void PreviewButton::paintButton(juce::Graphics& g, bool isHighlighted, bool isDown)
{
    const auto bounds = getLocalBounds().toFloat();
    if (isHighlighted || isDown)
    {
        g.setColour(theme::controlHover);
        g.fillRoundedRectangle(bounds, theme::cornerRadius);
    }

    const auto on = getToggleState();
    const auto colour = on ? theme::accent : (isHighlighted ? theme::text : theme::textDim);

    // Headband: an arc over the top, from 9 o'clock to 3 o'clock.
    const auto r = bounds.withSizeKeepingCentre(12.0f, 11.0f);
    const auto radius = r.getWidth() * 0.5f;
    juce::Path band;
    band.addCentredArc(r.getCentreX(), r.getY() + radius, radius, radius, 0.0f, -juce::MathConstants<float>::halfPi,
                       juce::MathConstants<float>::halfPi, true);
    g.setColour(colour);
    g.strokePath(band, juce::PathStrokeType(1.4f));

    // Ear cups.
    const auto cupH = r.getHeight() - radius + 1.0f;
    g.fillRoundedRectangle(r.getX() - 0.7f, r.getBottom() - cupH, 3.6f, cupH, 1.0f);
    g.fillRoundedRectangle(r.getRight() - 2.9f, r.getBottom() - cupH, 3.6f, cupH, 1.0f);
}

//==============================================================================================
PreviewStrip::PreviewStrip(juce::AudioFormatManager& formats) : thumbnail(256, formats, cache)
{
    thumbnail.addChangeListener(this);
    setInterceptsMouseClicks(false, false);
}

PreviewStrip::~PreviewStrip() { thumbnail.removeChangeListener(this); }

void PreviewStrip::setFile(const juce::File& f)
{
    if (f == file)
        return;

    file = f;
    thumbnail.setSource(file.existsAsFile() ? new juce::FileInputSource(file) : nullptr);
    repaint();
}

void PreviewStrip::paint(juce::Graphics& g)
{
    g.fillAll(theme::laneBackground);
    g.setColour(theme::outline);
    g.fillRect(0, 0, getWidth(), 1);

    auto area = getLocalBounds().withTrimmedTop(1).reduced(2, 2);
    const auto length = thumbnail.getTotalLength();

    if (file == juce::File() || thumbnail.getNumChannels() == 0 || length <= 0.0)
    {
        g.setColour(theme::textDim.withAlpha(0.6f));
        g.setFont(theme::font(11.0f));
        g.drawText(file == juce::File() ? juce::String("No file selected") : juce::String("Loading..."), area,
                   juce::Justification::centred);
        return;
    }

    // Draw mono-summed overview (both channels overlaid) so the strip stays legible at ~40 px.
    g.setColour(theme::accent.withAlpha(0.85f));
    for (int ch = 0; ch < thumbnail.getNumChannels(); ++ch)
        thumbnail.drawChannel(g, area, 0.0, length, ch, 1.0f);

    // Duration in the corner.
    const auto secs = juce::roundToInt(length);
    const auto label = juce::String(secs / 60) + ":" + juce::String(secs % 60).paddedLeft('0', 2);
    g.setFont(theme::font(10.0f));
    const auto labelArea = area.removeFromRight(36).removeFromTop(12);
    g.setColour(theme::laneBackground.withAlpha(0.7f));
    g.fillRect(labelArea);
    g.setColour(theme::text);
    g.drawText(label, labelArea, juce::Justification::centred);
}

} // namespace gedit::ui::browser
