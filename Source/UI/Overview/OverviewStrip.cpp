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

#include "UI/Overview/OverviewStrip.h"

#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
/** RMS is drawn scaled up by this (a full-scale sine's RMS is 0.71 of its peak; loud music's is
    nearer 0.3), so the body fills a good part of the peak outline. */
constexpr float rmsScale = 1.4f;

const dsp::analysis::BandWaveform::ColourMapping& colourMapping()
{
    static const dsp::analysis::BandWaveform::ColourMapping mapping{
        theme::overviewLowWeight, theme::overviewMidWeight, theme::overviewHighWeight, theme::overviewColourContrast};
    return mapping;
}

/** The additive blend of the three band colours for a bin (each channel clipped at full). */
juce::Colour bandColour(const dsp::analysis::BandWaveform::Bin& bin, float brightness = 1.0f)
{
    const auto mix = dsp::analysis::BandWaveform::colourMix(bin, colourMapping());
    const auto channel = [&](float low, float mid, float high)
    { return juce::jlimit(0.0f, 1.0f, (mix[0] * low + mix[1] * mid + mix[2] * high) * brightness); };
    const auto& l = theme::overviewLow;
    const auto& m = theme::overviewMid;
    const auto& h = theme::overviewHigh;
    return juce::Colour::fromFloatRGBA(channel(l.getFloatRed(), m.getFloatRed(), h.getFloatRed()),
                                       channel(l.getFloatGreen(), m.getFloatGreen(), h.getFloatGreen()),
                                       channel(l.getFloatBlue(), m.getFloatBlue(), h.getFloatBlue()), 1.0f);
}

juce::Colour gridColour(OverviewLayout::Line line)
{
    switch (line)
    {
        case OverviewLayout::Line::beat: return theme::overviewGridBeat;
        case OverviewLayout::Line::bar: return theme::overviewGridBar;
        case OverviewLayout::Line::phrase4: return theme::overviewGridPhrase4;
        case OverviewLayout::Line::phrase8: return theme::overviewGridPhrase8;
        case OverviewLayout::Line::phrase16: return theme::overviewGridPhrase16;
        case OverviewLayout::Line::none: break;
    }
    return juce::Colours::transparentBlack;
}
} // namespace

OverviewStrip::OverviewStrip(model::Edit& e, model::EditorState& state, engine::AudioEngine& eng)
    : edit(e),
      editorState(state),
      engine(eng)
{
    setOpaque(true);
    setTooltip("Overview of the whole mix, coloured by frequency: red lows, green mids, blue highs. "
               "Click or drag to move the playhead (Cmd: off the grid), drag the box to scroll the "
               "arrangement, hover to magnify a bar. Show or hide it from the View menu.");
    edit.addListener(this);
    scheduleRender();
    startTimerHz(30);
}

OverviewStrip::~OverviewStrip()
{
    edit.removeListener(this);
    jobs.cancelAll();
}

bool OverviewStrip::isRendering() const { return debounce.isTimerRunning() || renderJob != 0; }

// --- rendering -------------------------------------------------------------------------------
void OverviewStrip::editChanged() { scheduleRender(); }

void OverviewStrip::scheduleRender()
{
    if (!isVisible())
    {
        renderPending = true;
        return;
    }
    debounce.startTimer(debounceMs);
}

void OverviewStrip::visibilityChanged()
{
    if (isVisible() && renderPending)
    {
        renderPending = false;
        scheduleRender();
    }
}

void OverviewStrip::startRender()
{
    debounce.stopTimer();
    if (renderJob != 0)
        jobs.cancel(renderJob); // stale: its completion is ignored

    // The engine has already published this change (it hears of edits before the debounce ends),
    // so this is exactly what playback is playing.
    auto playback = engine.getPlaybackAudio();
    engine::OverviewRequest request;
    request.snapshot = std::move(playback.snapshot);
    request.audio = std::move(playback.audio);

    auto job = std::make_unique<engine::OverviewRenderJob>(std::move(request));
    auto slot = job->getResultSlot();
    const auto thisGeneration = ++generation;
    renderJob = jobs.add(std::move(job),
                         [this, slot, thisGeneration](const juce::Result& result)
                         {
                             if (thisGeneration != generation)
                                 return; // superseded by a newer render
                             renderJob = 0;
                             if (result.wasOk() && *slot != nullptr)
                                 setResult(*slot);
                         });
}

void OverviewStrip::setResult(std::shared_ptr<const engine::OverviewResult> result)
{
    current = std::move(result);
    rebuildImage();
    repaint();
}

double OverviewStrip::getSecondsPerBeat() const
{
    if (current != nullptr && current->snapshot != nullptr && current->snapshot->secondsPerBeat > 0.0)
        return current->snapshot->secondsPerBeat;
    return edit.secondsPerBeat();
}

OverviewLayout OverviewStrip::getLayout() const
{
    OverviewLayout layout;
    layout.width = getWidth();
    if (current != nullptr && current->snapshot != nullptr && current->snapshot->secondsPerBeat > 0.0)
    {
        const auto& snapshot = *current->snapshot;
        layout.beatsPerBar = snapshot.beatsPerBar;
        layout.totalBeats =
            OverviewLayout::totalBeatsFor(snapshot.getEndSeconds() / snapshot.secondsPerBeat, snapshot.beatsPerBar);
    }
    else
    {
        layout.beatsPerBar = edit.getBeatGrid().getBeatsPerBar();
        layout.totalBeats = OverviewLayout::totalBeatsFor(edit.getLengthBeats(), layout.beatsPerBar);
    }
    return layout;
}

void OverviewStrip::rebuildImage()
{
    const auto scale =
        juce::jmax(1.0f, static_cast<float>(juce::Component::getApproximateScaleFactorForComponent(this)));
    const auto pw = juce::roundToInt(static_cast<float>(getWidth()) * scale);
    const auto ph = juce::roundToInt(static_cast<float>(getHeight()) * scale);
    if (pw <= 0 || ph <= 0)
    {
        image = {};
        return;
    }

    image = juce::Image(juce::Image::RGB, pw, ph, false);
    const auto layout = getLayout();
    const auto centre = static_cast<float>(ph) * 0.5f;
    {
        juce::Graphics g(image);
        g.fillAll(theme::overviewBackground);
        g.setColour(theme::overviewCentreLine);
        g.fillRect(0.0f, centre - 0.5f * scale, static_cast<float>(pw), scale);
    }

    if (current != nullptr && !current->waveform.bins.empty() && !layout.isEmpty())
    {
        const auto& wave = current->waveform;
        waveformGain = 1.0f / juce::jmax(1.0e-4f, wave.getPeak());
        const auto secondsPerPixel = layout.totalBeats * getSecondsPerBeat() / pw;
        const auto maxHalf = centre - scale;

        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
        for (int x = 0; x < pw; ++x)
        {
            const auto bin = wave.summarise(x * secondsPerPixel, (x + 1) * secondsPerPixel);
            const auto half = juce::jmin(1.0f, bin.peak * waveformGain) * maxHalf;
            if (half <= 0.0f)
                continue;

            // The RMS body in full colour, the peaks around it dimmer, so kicks and drops stand out
            // even in a loud master whose peaks are nearly flat.
            const auto body = juce::jmin(half, bin.getRms() * waveformGain * rmsScale * maxHalf);
            const auto colour = bandColour(bin);
            const auto peakColour = colour.withMultipliedBrightness(theme::overviewPeakBrightness);
            const auto top = juce::jmax(0, static_cast<int>(std::floor(centre - half)));
            const auto bottom = juce::jmin(ph - 1, static_cast<int>(std::ceil(centre + half)));
            for (int y = top; y <= bottom; ++y)
            {
                const auto distance = std::abs(static_cast<float>(y) + 0.5f - centre);
                pixels.setPixelColour(x, y, distance <= body ? colour : peakColour);
            }
        }
    }

    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(scale));
    drawGrid(g, layout, static_cast<float>(getHeight()));
}

void OverviewStrip::drawGrid(juce::Graphics& g, const OverviewLayout& layout, float height) const
{
    if (layout.isEmpty())
        return;

    const auto beatsPerBar = juce::jmax(1, layout.beatsPerBar);
    const auto step = layout.showsBeats() ? 1 : juce::jmax(1, layout.getBarStep()) * beatsPerBar;
    const auto total = static_cast<juce::int64>(std::floor(layout.totalBeats + 1.0e-9));

    // Bar numbers on phrase lines, as far apart as needed to fit.
    int barsPerLabel = 16;
    while (layout.getPixelsPerBeat() * beatsPerBar * barsPerLabel < 30.0 && barsPerLabel < (1 << 24))
        barsPerLabel *= 2;

    g.setFont(theme::font(10.0f));
    for (juce::int64 beat = 0; beat <= total; beat += step)
    {
        const auto line = layout.visibleLineAt(beat);
        if (line == OverviewLayout::Line::none)
            continue;
        const auto x = static_cast<float>(layout.beatToX(static_cast<double>(beat)));
        g.setColour(gridColour(line));
        g.fillRect(x, 0.0f, 1.0f, height);

        const auto bar = beat / beatsPerBar;
        if (beat % beatsPerBar == 0 && bar % barsPerLabel == 0 && beat < total)
        {
            g.setColour(theme::overviewGridLabel);
            g.drawText(juce::String(bar + 1), juce::Rectangle<float>(x + 3.0f, 1.0f, 40.0f, 11.0f),
                       juce::Justification::centredLeft, false);
        }
    }
}

// --- painting --------------------------------------------------------------------------------
juce::Rectangle<float> OverviewStrip::getViewBox() const
{
    if (!visibleRange.has_value())
        return {};
    const auto layout = getLayout();
    if (layout.isEmpty())
        return {};
    const auto x0 = static_cast<float>(layout.beatToX(visibleRange->start));
    const auto x1 = static_cast<float>(layout.beatToX(visibleRange->end));
    return juce::Rectangle<float>(x0, 0.0f, juce::jmax(2.0f, x1 - x0), static_cast<float>(getHeight()))
        .getIntersection(getLocalBounds().toFloat());
}

juce::Rectangle<float> OverviewStrip::getLoupeBounds() const
{
    if (!hoverX.has_value() || drag != Drag::none || current == nullptr || current->waveform.bins.empty())
        return {};
    const auto width = juce::jmin(static_cast<float>(theme::overviewLoupeWidth), getWidth() * 0.5f);
    const auto left = juce::jlimit(0.0f, juce::jmax(0.0f, getWidth() - width), *hoverX - width * 0.5f);
    return {left, 0.0f, width, static_cast<float>(getHeight())};
}

void OverviewStrip::paint(juce::Graphics& g)
{
    if (image.isValid())
        g.drawImage(image, getLocalBounds().toFloat());
    else
        g.fillAll(theme::overviewBackground);

    const auto layout = getLayout();
    if (current != nullptr && current->waveform.bins.empty() && !isRendering())
    {
        g.setColour(theme::overviewEmptyText);
        g.setFont(theme::font(12.0f));
        g.drawText("The overview shows the whole mix once there is audio in the arrangement", getLocalBounds(),
                   juce::Justification::centred, true);
    }

    // What the arrangement has in view.
    if (const auto box = getViewBox(); !box.isEmpty() && box.getWidth() < getWidth() - 1.0f)
    {
        g.setColour(theme::overviewViewBoxFill);
        g.fillRect(box);
        g.setColour(theme::overviewViewBox);
        g.drawRect(box, 1.0f);
    }

    if (!layout.isEmpty())
    {
        g.setColour(theme::playhead);
        g.fillRect(static_cast<float>(layout.beatToX(playheadBeats)) - 0.5f, 0.0f, 1.5f,
                   static_cast<float>(getHeight()));
    }

    paintLoupe(g);
}

void OverviewStrip::paintLoupe(juce::Graphics& g) const
{
    const auto bounds = getLoupeBounds();
    if (bounds.isEmpty())
        return;

    const auto layout = getLayout();
    const auto& wave = current->waveform;
    const auto spb = getSecondsPerBeat();
    const auto beatsPerBar = static_cast<double>(juce::jmax(1, layout.beatsPerBar));

    // One bar centred on the pointer, at the analysis resolution.
    const auto centreBeat = layout.xToBeat(*hoverX);
    const auto startBeat = centreBeat - beatsPerBar * 0.5;
    const auto beatsPerPixel = beatsPerBar / bounds.getWidth();
    const auto toX = [&](double beat)
    { return bounds.getX() + static_cast<float>((beat - startBeat) / beatsPerPixel); };

    g.setColour(theme::overviewBackground);
    g.fillRect(bounds);

    const auto centre = bounds.getCentreY();
    const auto maxHalf = bounds.getHeight() * 0.5f - 1.0f;
    const auto columns = static_cast<int>(bounds.getWidth());
    for (int i = 0; i < columns; ++i)
    {
        const auto beat = startBeat + i * beatsPerPixel;
        if (beat < 0.0)
            continue;
        const auto bin = wave.summarise(beat * spb, (beat + beatsPerPixel) * spb);
        const auto half = juce::jmin(1.0f, bin.peak * waveformGain) * maxHalf;
        if (half <= 0.0f)
            continue;
        const auto body = juce::jmin(half, bin.getRms() * waveformGain * rmsScale * maxHalf);
        const auto colour = bandColour(bin);
        g.setColour(colour.withMultipliedBrightness(theme::overviewPeakBrightness));
        g.fillRect(bounds.getX() + static_cast<float>(i), centre - half, 1.0f, half * 2.0f);
        g.setColour(colour);
        g.fillRect(bounds.getX() + static_cast<float>(i), centre - body, 1.0f, body * 2.0f);
    }

    // Sixteenths faint, beats clear, the bar line strong.
    const auto sixteenthsPerBar = static_cast<juce::int64>(beatsPerBar) * 4;
    const auto first = juce::jmax<juce::int64>(0, static_cast<juce::int64>(std::ceil(startBeat * 4.0)));
    const auto last = static_cast<juce::int64>(std::floor((startBeat + beatsPerBar) * 4.0));
    for (auto sixteenth = first; sixteenth <= last; ++sixteenth)
    {
        const auto beat = static_cast<double>(sixteenth) / 4.0;
        const auto isBeat = sixteenth % 4 == 0;
        const auto isBar = sixteenth % sixteenthsPerBar == 0;
        g.setColour(isBar ? theme::overviewGridPhrase16
                          : (isBeat ? theme::overviewGridPhrase4 : theme::overviewGridBeat));
        g.fillRect(toX(beat), bounds.getY(), 1.0f, bounds.getHeight());
    }

    if (playheadBeats >= startBeat && playheadBeats <= startBeat + beatsPerBar)
    {
        g.setColour(theme::playhead);
        g.fillRect(toX(playheadBeats) - 0.5f, bounds.getY(), 1.5f, bounds.getHeight());
    }

    g.setColour(theme::overviewLoupeOutline);
    g.drawRect(bounds, 1.0f);
}

void OverviewStrip::resized() { rebuildImage(); }

// --- state polling ---------------------------------------------------------------------------
void OverviewStrip::timerCallback()
{
    const auto layout = getLayout();

    const auto position = engine.getPositionBeats();
    const auto oldX = static_cast<float>(layout.beatToX(playheadBeats));
    const auto newX = static_cast<float>(layout.beatToX(position));
    playheadBeats = position;
    if (std::abs(newX - oldX) >= 0.25f)
    {
        repaint(juce::Rectangle<float>(oldX - 2.0f, 0.0f, 4.0f, static_cast<float>(getHeight())).toNearestIntEdges());
        repaint(juce::Rectangle<float>(newX - 2.0f, 0.0f, 4.0f, static_cast<float>(getHeight())).toNearestIntEdges());
        if (!getLoupeBounds().isEmpty())
            repaint(getLoupeBounds().toNearestIntEdges().expanded(1));
    }

    const auto range = getVisibleRange ? getVisibleRange() : std::nullopt;
    if (range != visibleRange)
    {
        const auto oldBox = getViewBox();
        visibleRange = range;
        repaint(oldBox.getUnion(getViewBox()).toNearestIntEdges().expanded(2));
    }
}

// --- mouse -----------------------------------------------------------------------------------
void OverviewStrip::mouseMove(const juce::MouseEvent& e)
{
    const auto oldLoupe = getLoupeBounds();
    hoverX = e.position.x;
    repaint(oldLoupe.getUnion(getLoupeBounds()).toNearestIntEdges().expanded(2));

    const auto box = getViewBox();
    setMouseCursor(!box.isEmpty() && box.getWidth() < getWidth() - 1.0f && box.contains(e.position)
                       ? juce::MouseCursor::DraggingHandCursor
                       : juce::MouseCursor::NormalCursor);
}

void OverviewStrip::mouseExit(const juce::MouseEvent&)
{
    const auto oldLoupe = getLoupeBounds();
    hoverX.reset();
    repaint(oldLoupe.toNearestIntEdges().expanded(2));
}

void OverviewStrip::mouseDown(const juce::MouseEvent& e)
{
    const auto oldLoupe = getLoupeBounds();
    const auto box = getViewBox();
    if (!box.isEmpty() && box.getWidth() < getWidth() - 1.0f && box.contains(e.position) && visibleRange.has_value())
    {
        drag = Drag::viewBox;
        grabOffsetBeats = getLayout().xToBeat(e.position.x) - visibleRange->start;
    }
    else
    {
        drag = Drag::seek;
        seekTo(e.position.x, e.mods);
    }
    repaint(oldLoupe.toNearestIntEdges().expanded(2));
}

void OverviewStrip::mouseDrag(const juce::MouseEvent& e)
{
    hoverX = e.position.x;
    if (drag == Drag::viewBox)
    {
        if (onScrollRequested)
            onScrollRequested(juce::jmax(0.0, getLayout().xToBeat(e.position.x) - grabOffsetBeats));
    }
    else if (drag == Drag::seek)
    {
        seekTo(e.position.x, e.mods);
    }
}

void OverviewStrip::mouseUp(const juce::MouseEvent& e)
{
    drag = Drag::none;
    hoverX = e.position.x;
    repaint(getLoupeBounds().toNearestIntEdges().expanded(2));
}

void OverviewStrip::seekTo(float x, const juce::ModifierKeys& mods)
{
    const auto layout = getLayout();
    if (layout.isEmpty())
        return;

    auto beat = layout.xToBeat(x);
    if (!mods.isCommandDown())
        beat = editorState.snap(beat);
    beat = juce::jmax(0.0, beat);

    editorState.setInsertMarkerBeats(beat);
    engine.setPositionBeats(beat);

    // Bring the arrangement to the new position if it is out of view.
    if (visibleRange.has_value() && onScrollRequested && !visibleRange->contains(beat))
        onScrollRequested(juce::jmax(0.0, beat - visibleRange->length() * 0.5));
}

} // namespace gedit::ui
