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

#include "BarRuler.h"

#include "Engine/AudioEngine.h"

namespace gedit::ui
{

namespace
{
constexpr float braceHeight = 7.0f;
constexpr float braceEdgeGrab = 5.0f; // px either side of a brace end that grabs it
constexpr double minLoopBeats = 1.0 / 16.0;

bool nearlyMultiple(double value, double step)
{
    const auto r = value / step;
    return std::abs(r - std::round(r)) < 1.0e-6;
}
} // namespace

BarRuler::BarRuler(model::Edit& e, model::EditorState& s, TimelineZoom& z, engine::AudioEngine& eng)
    : TimelineStrip(e, s, z),
      engine(eng)
{
    setOpaque(true);
    setRepaintsOnMouseActivity(false);
}

juce::Rectangle<float> BarRuler::braceBounds() const
{
    const auto& loop = edit.getLoop().range;
    const auto x1 = zoom.beatToXf(loop.start);
    const auto x2 = zoom.beatToXf(loop.end);
    const auto h = static_cast<float>(getHeight());
    return {x1, h - braceHeight - 1.0f, juce::jmax(1.0f, x2 - x1), braceHeight};
}

BarRuler::Zone BarRuler::zoneAt(juce::Point<int> p) const
{
    // The brace lives in the lower half of the ruler; the upper half always scrubs.
    if (static_cast<float>(p.y) < static_cast<float>(getHeight()) * 0.45f)
        return Zone::none;

    const auto b = braceBounds();
    const auto x = static_cast<float>(p.x);
    if (std::abs(x - b.getX()) <= braceEdgeGrab)
        return Zone::braceStart;
    if (std::abs(x - b.getRight()) <= braceEdgeGrab)
        return Zone::braceEnd;
    if (x > b.getX() && x < b.getRight())
        return Zone::braceBody;
    return Zone::none;
}

void BarRuler::paint(juce::Graphics& g)
{
    const auto w = static_cast<float>(getWidth());
    const auto h = static_cast<float>(getHeight());
    g.fillAll(theme::panelRaised);

    const auto& grid = edit.getBeatGrid();
    const auto levels = GridLevels::compute(zoom, grid.getBeatsPerBar(), editorState.getGridDivisionBeats());
    const auto bpb = static_cast<double>(levels.beatsPerBar);

    // Only walk the beats in the area being repainted (plus room for a label hanging into it).
    const auto clip = g.getClipBounds();
    const auto b0 = juce::jmax(0.0, zoom.xToBeat(clip.getX() - 48));
    const auto b1 = zoom.xToBeat(clip.getRight() + 1);

    // Loop range: faint band across the ruler.
    const auto& loop = edit.getLoop();
    const auto loopColour = loop.enabled ? theme::loop : theme::loopOff;
    const auto brace = braceBounds();
    g.setColour(loopColour.withAlpha(loop.enabled ? 0.12f : 0.07f));
    g.fillRect(brace.getX(), 0.0f, brace.getWidth(), h);

    // Sub-grid and beat ticks.
    if (levels.subStep > 0.0)
    {
        g.setColour(theme::textDim.withAlpha(0.25f));
        for (auto b = std::ceil(b0 / levels.subStep) * levels.subStep; b <= b1; b += levels.subStep)
            if (!nearlyMultiple(b, 1.0))
                g.fillRect(juce::Rectangle<float>(zoom.beatToXf(b), h - 3.0f, 1.0f, 3.0f));
    }

    if (levels.showBeats)
    {
        g.setColour(theme::textDim.withAlpha(0.45f));
        for (auto b = std::ceil(b0); b <= b1; b += 1.0)
            if (!nearlyMultiple(b, bpb))
                g.fillRect(juce::Rectangle<float>(zoom.beatToXf(b), h - 5.0f, 1.0f, 5.0f));
    }

    // Bars: tall tick + number on labelled bars, short tick on the others.
    g.setFont(theme::font(11.0f));
    const auto labelStep = static_cast<double>(levels.barsPerLabel);
    const auto barStep = levels.showBarLines ? 1.0 : labelStep;
    const auto firstBar = std::floor(b0 / bpb / barStep) * barStep;

    for (auto bar = firstBar; bar * bpb <= b1; bar += barStep)
    {
        const auto x = zoom.beatToXf(bar * bpb);
        const bool labelled = nearlyMultiple(bar, labelStep);
        if (labelled)
        {
            g.setColour(theme::textDim.withAlpha(0.8f));
            g.fillRect(juce::Rectangle<float>(x, 0.0f, 1.0f, h));
            g.setColour(theme::text);
            g.drawText(juce::String(static_cast<int>(bar) + 1), juce::Rectangle<float>(x + 3.0f, 1.0f, 44.0f, 12.0f),
                       juce::Justification::centredLeft, false);
        }
        else
        {
            g.setColour(theme::textDim.withAlpha(0.6f));
            g.fillRect(juce::Rectangle<float>(x, h - 8.0f, 1.0f, 8.0f));
        }
    }

    // Zoomed in far enough: label the beats inside each bar as bar.beat (dimmer).
    if (levels.labelBeats)
    {
        g.setFont(theme::font(10.0f));
        g.setColour(theme::textDim);
        for (auto b = std::ceil(b0); b <= b1; b += 1.0)
        {
            if (nearlyMultiple(b, bpb))
                continue;
            const auto barNum = static_cast<int>(std::floor(b / bpb + 1.0e-9));
            const auto beatNum = static_cast<int>(std::llround(b - barNum * bpb));
            g.drawText(juce::String(barNum + 1) + "." + juce::String(beatNum + 1),
                       juce::Rectangle<float>(zoom.beatToXf(b) + 3.0f, 1.0f, 40.0f, 12.0f),
                       juce::Justification::centredLeft, false);
        }
    }

    // Loop brace: a bar with heavier end caps, like a bracket.
    {
        const auto active = hoverZone != Zone::none || drag == Drag::brace;
        auto c = active ? loopColour.brighter(0.25f) : loopColour;
        g.setColour(c.withAlpha(loop.enabled ? 0.9f : 0.7f));
        g.fillRoundedRectangle(brace, 1.5f);

        g.setColour(c.darker(0.6f));
        const auto capW = juce::jmin(3.0f, brace.getWidth() * 0.5f);
        g.fillRect(brace.withWidth(capW).withTop(brace.getY() - 3.0f));
        g.fillRect(brace.withLeft(brace.getRight() - capW).withTop(brace.getY() - 3.0f));
    }

    // Insert marker flag (stopped) or playhead flag (playing).
    {
        const auto x = zoom.beatToXf(isPlaying() ? getPlayheadBeats() : editorState.getInsertMarkerBeats());
        juce::Path tri;
        tri.addTriangle(x - 4.5f, 0.0f, x + 4.5f, 0.0f, x, 6.0f);
        g.setColour(isPlaying() ? theme::playhead : theme::insertMarker);
        g.fillPath(tri);
        drawPositionLine(g, 0.0f, h);
    }

    g.setColour(theme::outline);
    g.fillRect(0.0f, h - 1.0f, w, 1.0f);
}

// --- mouse ------------------------------------------------------------------------------------

void BarRuler::mouseMove(const juce::MouseEvent& e)
{
    const auto z = zoneAt(e.getPosition());
    if (z != hoverZone)
    {
        hoverZone = z;
        repaint(braceBounds().expanded(4.0f, 4.0f).getSmallestIntegerContainer());
    }

    switch (z)
    {
        case Zone::braceStart:
        case Zone::braceEnd: setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); break;
        case Zone::braceBody: setMouseCursor(juce::MouseCursor::DraggingHandCursor); break;
        case Zone::none: setMouseCursor(juce::MouseCursor::NormalCursor); break;
    }
}

void BarRuler::mouseExit(const juce::MouseEvent&)
{
    if (hoverZone != Zone::none && drag == Drag::none)
    {
        hoverZone = Zone::none;
        repaint();
    }
}

void BarRuler::mouseDown(const juce::MouseEvent& e)
{
    beatAtDown = zoom.xToBeat(e.position.x);
    dragZone = zoneAt(e.getPosition());

    if (dragZone != Zone::none)
    {
        drag = Drag::brace;
        loopAtDown = edit.getLoop();
        edit.beginGesture("Change Loop");
        return;
    }

    // Scrub: jump the insert marker and the playhead.
    drag = Drag::scrub;
    scrubMoved = false;
    ppbAtDown = zoom.getPixelsPerBeat();
    const auto beat = juce::jmax(0.0, snapUnlessCmd(beatAtDown, e.mods));
    editorState.setInsertMarkerBeats(beat);
    engine.setPositionBeats(beat);
}

void BarRuler::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == Drag::brace)
    {
        auto loop = loopAtDown;
        const auto rawDelta = zoom.xToBeat(e.position.x) - beatAtDown;
        const auto len = loop.range.length();

        switch (dragZone)
        {
            case Zone::braceBody:
            {
                const auto start = juce::jmax(0.0, snapUnlessCmd(loopAtDown.range.start + rawDelta, e.mods));
                loop.range = {start, start + len};
                break;
            }
            case Zone::braceStart:
            {
                const auto start = juce::jmax(0.0, snapUnlessCmd(loopAtDown.range.start + rawDelta, e.mods));
                loop.range.start = juce::jmin(start, loop.range.end - minLoopBeats);
                break;
            }
            case Zone::braceEnd:
            {
                const auto end = snapUnlessCmd(loopAtDown.range.end + rawDelta, e.mods);
                loop.range.end = juce::jmax(end, loop.range.start + minLoopBeats);
                break;
            }
            case Zone::none: break;
        }

        edit.setLoop(loop);
        return;
    }

    if (drag == Drag::scrub)
    {
        // Ableton-style: vertical drag zooms around the click point, horizontal drag scrolls.
        if (!scrubMoved && e.getDistanceFromDragStart() < 4)
            return;
        scrubMoved = true;

        const auto dy = static_cast<double>(e.getDistanceFromDragStartY());
        const auto ppb = ppbAtDown * std::pow(2.0, dy / 60.0);
        zoom.setPixelsPerBeat(ppb, e.position.x);
        zoom.setScrollBeats(beatAtDown - e.position.x / zoom.getPixelsPerBeat());
    }
}

void BarRuler::mouseUp(const juce::MouseEvent&)
{
    if (drag == Drag::brace)
        edit.endGesture();
    drag = Drag::none;
    dragZone = Zone::none;
}

void BarRuler::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (zoneAt(e.getPosition()) != Zone::none)
        edit.setLoopEnabled(!edit.getLoop().enabled);
}

} // namespace gedit::ui
