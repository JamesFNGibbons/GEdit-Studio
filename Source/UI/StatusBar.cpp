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

#include "StatusBar.h"
#include "Theme.h"

namespace gedit::ui
{

namespace
{
constexpr double messageDurationMs = 3000.0;
} // namespace

StatusBar::StatusBar()
{
    setInterceptsMouseClicks(false, false);

    // UTF-8 escapes keep the source ASCII: U+00B7 middle dot, U+2318 Command key symbol.
    const auto dot = juce::String::fromUTF8("  \xc2\xb7  ");
    const auto cmd = juce::String::fromUTF8("\xe2\x8c\x98");
    hints = "Space: Play/Stop" + dot + cmd + "E: Split" + dot + cmd + "D: Duplicate" + dot + cmd + "Z: Undo";
    juce::Desktop::getInstance().addGlobalMouseListener(&watcher);
}

StatusBar::~StatusBar() { juce::Desktop::getInstance().removeGlobalMouseListener(&watcher); }

void StatusBar::setMessage(const juce::String& text)
{
    message = text;
    messageExpiryMs = juce::Time::getMillisecondCounterHiRes() + messageDurationMs;
    startTimer(100);
    repaint();
}

void StatusBar::setHintText(const juce::String& text)
{
    hints = text;
    repaint();
}

void StatusBar::timerCallback()
{
    if (juce::Time::getMillisecondCounterHiRes() >= messageExpiryMs)
    {
        stopTimer();
        message.clear();
        updateHoverText();
        repaint();
    }
}

juce::String StatusBar::findTooltipFor(juce::Component* c)
{
    for (; c != nullptr; c = c->getParentComponent())
        if (auto* client = dynamic_cast<juce::TooltipClient*>(c))
            if (auto tip = client->getTooltip(); tip.isNotEmpty())
                return tip;

    return {};
}

void StatusBar::updateHoverText()
{
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    auto text = findTooltipFor(under);

    if (text != hoverText)
    {
        hoverText = std::move(text);
        if (message.isEmpty())
            repaint();
    }
}

void StatusBar::paint(juce::Graphics& g)
{
    g.fillAll(theme::panelRaised);
    g.setColour(theme::outline);
    g.fillRect(0, 0, getWidth(), 1);

    auto area = getLocalBounds().withTrimmedTop(1).reduced(8, 0);
    const auto font = theme::font(11.5f);
    g.setFont(font);

    // Hints on the right get their natural width (but never more than half the bar).
    if (hints.isNotEmpty())
    {
        const auto hintWidth =
            juce::jmin(area.getWidth() / 2, juce::GlyphArrangement::getStringWidthInt(font, hints) + 4);
        g.setColour(theme::textDim);
        g.drawText(hints, area.removeFromRight(hintWidth), juce::Justification::centredRight, true);
        area.removeFromRight(16);
    }

    // Temporary message wins over hover help.
    if (message.isNotEmpty())
    {
        g.setColour(theme::accent);
        g.drawText(message, area, juce::Justification::centredLeft, true);
    }
    else if (hoverText.isNotEmpty())
    {
        g.setColour(theme::text);
        g.drawText(hoverText, area, juce::Justification::centredLeft, true);
    }
}

} // namespace gedit::ui
