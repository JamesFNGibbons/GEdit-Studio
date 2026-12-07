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

#include "TimeRuler.h"

namespace gedit::ui
{

TimeRuler::TimeRuler(model::Edit& e, model::EditorState& s, TimelineZoom& z) : TimelineStrip(e, s, z)
{
    setOpaque(true);
}

juce::String TimeRuler::format(double seconds, double step)
{
    const auto totalMs = static_cast<juce::int64>(std::llround(seconds * 1000.0));
    const auto mins = totalMs / 60000;
    const auto secs = (totalMs / 1000) % 60;
    auto s = juce::String(mins) + ":" + juce::String(secs).paddedLeft('0', 2);

    if (step < 1.0)
    {
        const auto ms = totalMs % 1000;
        s << "." << (step < 0.1 ? juce::String(ms).paddedLeft('0', 3) : juce::String(ms / 100));
    }
    return s;
}

void TimeRuler::paint(juce::Graphics& g)
{
    const auto h = static_cast<float>(getHeight());
    g.fillAll(theme::panelRaised);
    g.setColour(theme::outline);
    g.fillRect(0.0f, 0.0f, static_cast<float>(getWidth()), 1.0f);

    const auto spb = edit.secondsPerBeat();
    const auto pxPerSecond = zoom.getPixelsPerBeat() / spb;

    // Pick the smallest "nice" label step at least ~64 px wide.
    static constexpr double steps[] = {0.01, 0.025, 0.05, 0.1,  0.25,  0.5,   1.0,   2.0,    5.0,
                                       10.0, 15.0,  30.0, 60.0, 120.0, 300.0, 600.0, 1200.0, 3600.0};
    double step = steps[std::size(steps) - 1];
    for (auto s : steps)
    {
        if (s * pxPerSecond >= 64.0)
        {
            step = s;
            break;
        }
    }
    const auto minorStep = step / (step >= 15.0 && step < 60.0 ? 3.0 : 5.0);

    const auto clip = g.getClipBounds();
    const auto t0 = juce::jmax(0.0, zoom.xToBeat(clip.getX() - 60) * spb);
    const auto t1 = zoom.xToBeat(clip.getRight() + 1) * spb;

    g.setColour(theme::textDim.withAlpha(0.35f));
    for (auto t = std::ceil(t0 / minorStep) * minorStep; t <= t1; t += minorStep)
        g.fillRect(juce::Rectangle<float>(static_cast<float>(zoom.beatToX(t / spb)), 1.0f, 1.0f, 3.0f));

    g.setFont(theme::font(10.5f));
    for (auto i = std::ceil(t0 / step); i * step <= t1; i += 1.0)
    {
        const auto t = i * step;
        const auto x = static_cast<float>(zoom.beatToX(t / spb));
        g.setColour(theme::textDim.withAlpha(0.8f));
        g.fillRect(juce::Rectangle<float>(x, 1.0f, 1.0f, 6.0f));
        g.setColour(theme::textDim);
        g.drawText(format(t, step), juce::Rectangle<float>(x + 3.0f, 2.0f, 60.0f, h - 3.0f),
                   juce::Justification::centredLeft, false);
    }

    drawPositionLine(g, 0.0f, h);
}

void TimeRuler::mouseDown(const juce::MouseEvent& e)
{
    const auto beat = juce::jmax(0.0, snapUnlessCmd(zoom.xToBeat(e.position.x), e.mods));
    editorState.setInsertMarkerBeats(beat);
    if (onPositionClicked)
        onPositionClicked(beat);
}

} // namespace gedit::ui
