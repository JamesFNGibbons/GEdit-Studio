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

#include "LevelMeter.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr double peakHoldMs = 1500.0;      // how long the peak tick stays put
constexpr float peakFallPerUpdate = 0.02f; // then how fast it falls, per setLevels() call

// Zone boundaries as proportions of the meter: below -18 dB green, -18..-6 dB yellow, above red.
constexpr float midZone = (-18.0f - LevelMeter::minDb) / -LevelMeter::minDb;
constexpr float highZone = (-6.0f - LevelMeter::minDb) / -LevelMeter::minDb;

juce::Colour zoneColour(float proportion)
{
    if (proportion >= highZone)
        return theme::meterHigh;
    if (proportion >= midZone)
        return theme::meterMid;
    return theme::meterLow;
}
} // namespace

float LevelMeter::toProportion(float linear) noexcept
{
    const auto db = linear > 0.0f ? juce::jmax(minDb, 20.0f * std::log10(linear)) : minDb;
    return juce::jlimit(0.0f, 1.0f, (db - minDb) / -minDb);
}

void LevelMeter::setLevels(float left, float right)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const std::array<float, 2> input{left, right};
    bool changed = false;

    for (size_t i = 0; i < channels.size(); ++i)
    {
        auto& ch = channels[i];
        const auto level = toProportion(input[i]);

        auto peak = ch.peak;
        if (level >= peak)
        {
            peak = level;
            ch.peakTimeMs = now;
        }
        else if (now - ch.peakTimeMs > peakHoldMs)
        {
            peak = juce::jmax(level, peak - peakFallPerUpdate);
        }

        if (!juce::approximatelyEqual(level, ch.level) || !juce::approximatelyEqual(peak, ch.peak))
            changed = true;

        ch.level = level;
        ch.peak = peak;
    }

    if (changed)
        repaint();
}

void LevelMeter::drawBar(juce::Graphics& g, juce::Rectangle<float> area, const Channel& ch) const
{
    g.setColour(theme::background);
    g.fillRect(area);

    // Filled part, split into the three colour zones. Vertical bars fill from the bottom.
    const auto w = vertical ? area.getHeight() : area.getWidth();
    const auto fillTo = ch.level * w;
    const auto segment = [&](float from, float to)
    {
        return vertical ? juce::Rectangle<float>(area.getX(), area.getBottom() - to, area.getWidth(), to - from)
                        : juce::Rectangle<float>(area.getX() + from, area.getY(), to - from, area.getHeight());
    };
    const std::array<std::pair<float, float>, 3> zones{{{0.0f, midZone}, {midZone, highZone}, {highZone, 1.0f}}};
    const std::array<juce::Colour, 3> colours{theme::meterLow, theme::meterMid, theme::meterHigh};

    for (size_t z = 0; z < zones.size(); ++z)
    {
        const auto x0 = zones[z].first * w;
        const auto x1 = juce::jmin(zones[z].second * w, fillTo);
        if (x1 > x0)
        {
            g.setColour(colours[z]);
            g.fillRect(segment(x0, x1));
        }
    }

    // Peak-hold tick.
    if (ch.peak > 0.0f)
    {
        const auto x = juce::jmax(0.0f, ch.peak * w - 1.5f);
        g.setColour(zoneColour(ch.peak));
        g.fillRect(segment(x, x + 1.5f));
    }
}

void LevelMeter::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();

    g.setColour(theme::outline);
    g.fillRoundedRectangle(r, theme::cornerRadius);

    r = r.reduced(1.0f);
    if (vertical)
    {
        const auto barWidth = (r.getWidth() - 1.0f) * 0.5f;
        drawBar(g, r.removeFromLeft(barWidth), channels[0]);
        r.removeFromLeft(1.0f);
        drawBar(g, r, channels[1]);
        return;
    }
    const auto barHeight = (r.getHeight() - 1.0f) * 0.5f;
    drawBar(g, r.removeFromTop(barHeight), channels[0]);
    r.removeFromTop(1.0f);
    drawBar(g, r, channels[1]);
}

} // namespace gedit::ui
