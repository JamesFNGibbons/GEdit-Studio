/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "SampleEditor.h"
#include "WarpMarkerLayout.h"

#include "Engine/AudioEngine.h"
#include "UI/Restore/RestoreRegions.h"
#include "UI/SourceThumbnails.h"
#include "UI/Theme.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

namespace gedit::ui
{

namespace
{
constexpr double minViewSpanSeconds = 0.05;
constexpr float minGridLineSpacing = 6.0f;  // px between drawn grid lines
constexpr float minBarLabelSpacing = 28.0f; // px between bar numbers
constexpr float firstBeatLabelWidth = 30.0f;

/** Floor-modulo for possibly negative bar indices. */
long long positiveMod(long long a, long long b) { return ((a % b) + b) % b; }
} // namespace

SampleEditor::SampleEditor(model::Edit& e, model::EditorState& s, engine::AudioEngine& en, SourceThumbnails& t)
    : edit(e),
      editorState(s),
      engine(en),
      thumbnails(t)
{
    setOpaque(true);
    setWantsKeyboardFocus(true); // for Shift+Z
    refresh();
    startTimerHz(30);
}

SampleEditor::~SampleEditor()
{
    stopTimer();
    if (inGesture)
        edit.endGesture();
}

//==============================================================================================
void SampleEditor::setClip(std::optional<juce::Uuid> newClipId)
{
    if (newClipId != clipId)
    {
        clipId = newClipId;
        playheadSeconds.reset();
    }
    refresh();
}

void SampleEditor::refresh()
{
    // New or reloaded source: show all of it.
    if (getSourceFile() != shownSource || std::abs(getSourceLength() - shownSourceLength) > 1.0e-9)
    {
        shownSource = getSourceFile();
        shownSourceLength = getSourceLength();
        zoomToFit();
    }

    // A warped clip shows its source's transients and beats as guides: detect them if needed (once).
    if (const auto* clip = getClip(); WarpMarkerLayout::drawsWarped(clip) &&
                                      WarpMarkerLayout::beatsFor(edit, editorState, clip->sourceId) == nullptr &&
                                      beatsRequestedFor != clip->sourceId)
    {
        beatsRequestedFor = clip->sourceId;
        editorState.requestSourceBeats(clip->sourceId);
    }
    if (hoverMarker && (getClip() == nullptr || *hoverMarker >= getClip()->warpMarkers.size()))
        hoverMarker.reset();
    repaint();
}

const model::Clip* SampleEditor::getClip() const { return clipId ? edit.findClip(*clipId) : nullptr; }

const model::Source* SampleEditor::getSource() const
{
    const auto* clip = getClip();
    return clip != nullptr ? edit.findSourceOfClip(*clip) : nullptr;
}

juce::File SampleEditor::getSourceFile() const
{
    const auto* source = getSource();
    return source != nullptr ? source->file : juce::File();
}

double SampleEditor::getSourceLength() const
{
    const auto* source = getSource();
    return source != nullptr ? source->lengthSeconds : 0.0;
}

model::BeatGrid SampleEditor::getSourceGrid() const
{
    const auto& project = edit.getBeatGrid();
    const auto* source = getSource();
    if (source == nullptr || source->bpm <= 0.0)
        return project; // tempo unknown: show the project grid
    return model::BeatGrid(source->bpm, source->firstBeatSeconds, project.getBeatsPerBar());
}

void SampleEditor::zoomToFit()
{
    viewStart = toDisplay(0.0);
    viewEnd = juce::jmax(viewStart + minViewSpanSeconds, toDisplay(getSourceLength()));
    repaint();
}

//==============================================================================================
// Coordinates
double SampleEditor::toDisplay(double sourceSeconds) const
{
    return WarpMarkerLayout::toDisplay(getClip(), edit.getClipTiming(), sourceSeconds);
}

double SampleEditor::fromDisplay(double display) const
{
    return WarpMarkerLayout::fromDisplay(getClip(), edit.getClipTiming(), display);
}

float SampleEditor::displayToX(double display) const
{
    const auto span = viewEnd - viewStart;
    return static_cast<float>((display - viewStart) / span * static_cast<double>(getWidth()));
}

double SampleEditor::xToDisplay(float x) const
{
    const auto width = juce::jmax(1, getWidth());
    return viewStart + static_cast<double>(x) / static_cast<double>(width) * (viewEnd - viewStart);
}

float SampleEditor::secondsToX(double seconds) const { return displayToX(toDisplay(seconds)); }

double SampleEditor::xToSeconds(float x) const { return fromDisplay(xToDisplay(x)); }

void SampleEditor::setViewRange(double start, double end)
{
    // The whole source, on the display axis.
    const auto first = toDisplay(0.0);
    const auto last = juce::jmax(first + minViewSpanSeconds, toDisplay(getSourceLength()));
    const auto span = juce::jlimit(minViewSpanSeconds, last - first, end - start);
    viewStart = juce::jlimit(first, last - span, start);
    viewEnd = viewStart + span;
    repaint();
}

void SampleEditor::zoomAround(double anchorDisplay, double factor)
{
    const auto span = viewEnd - viewStart;
    const auto fraction = (anchorDisplay - viewStart) / span;
    const auto newSpan = span * factor;
    const auto newStart = anchorDisplay - fraction * newSpan;
    setViewRange(newStart, newStart + newSpan);
}

void SampleEditor::drawWaveform(juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto file = getSourceFile();
    const auto zoom = editorState.getWaveformZoom();
    const auto from = fromDisplay(viewStart), to = fromDisplay(viewEnd);
    const auto* clip = getClip();
    if (!WarpMarkerLayout::drawsWarped(clip) || clip->warpMarkers.empty())
    {
        // Display seconds are source seconds.
        thumbnails.drawRange(g, file, area, from, to, zoom);
        return;
    }

    // Between markers the warp map is linear: draw each stretch into its own columns.
    const auto& markers = clip->warpMarkers;
    auto next = std::upper_bound(markers.begin(), markers.end(), from,
                                 [](double s, const model::WarpMarker& m) { return s < m.sourceSeconds; });
    auto a = from;
    while (a < to)
    {
        const auto b = next != markers.end() && next->sourceSeconds < to ? next->sourceSeconds : to;
        const auto x0 = juce::roundToInt(secondsToX(a));
        const auto x1 = juce::roundToInt(secondsToX(b));
        if (x1 > x0)
            thumbnails.drawRange(g, file, juce::Rectangle<int>(x0, area.getY(), x1 - x0, area.getHeight()), a, b, zoom);
        if (next == markers.end() || b >= to)
            break;
        a = b;
        ++next;
    }
}

//==============================================================================================
// Painting
void SampleEditor::paint(juce::Graphics& g)
{
    g.fillAll(theme::laneBackground);

    // Ruler background.
    auto ruler = getRulerArea();
    g.setColour(theme::panelRaised);
    g.fillRect(ruler);
    g.setColour(theme::outline);
    g.fillRect(ruler.removeFromBottom(1));

    if (getSource() == nullptr)
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(12.0f));
        g.drawText("No source loaded", getWaveArea(), juce::Justification::centred);
        return;
    }

    const auto* clip = getClip();

    // Tint the clip's region behind everything else.
    const auto wave = getWaveArea();
    if (clip != nullptr)
    {
        const auto x0 = secondsToX(clip->sourceStartSeconds), x1 = secondsToX(clip->sourceEndSeconds);
        g.setColour(clip->colour.withAlpha(0.10f));
        g.fillRect(
            juce::Rectangle<float>(x0, static_cast<float>(wave.getY()), x1 - x0, static_cast<float>(wave.getHeight())));
    }

    paintGrid(g);

    // Waveform: whole source dim, then the clip region again in the clip's colour.
    const auto waveArea = wave.reduced(0, 3).withTrimmedBottom(scrollIndicatorHeight);
    g.setColour(theme::textDim.withAlpha(0.75f));
    drawWaveform(g, waveArea);

    if (clip != nullptr)
        paintRegion(g, *clip);

    if (WarpMarkerLayout::drawsWarped(clip))
    {
        paintWarpGuides(g, *clip);
        paintWarpMarkers(g, *clip);
    }

    paintProblemRegions(g);

    paintFirstBeatMarker(g);

    if (playheadSeconds)
    {
        const auto x = secondsToX(*playheadSeconds);
        g.setColour(theme::playhead);
        g.fillRect(juce::Rectangle<float>(x - 0.5f, 0.0f, 1.0f, static_cast<float>(getHeight())));
    }

    paintScrollIndicator(g);

    if (!thumbnails.isLoaded(getSourceFile()))
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(12.0f));
        g.drawText("Loading waveform...", wave, juce::Justification::centred);
    }
}

void SampleEditor::paintGrid(juce::Graphics& g) const
{
    // On the display axis: a warped clip's beat line runs at its source's own tempo, so the grid stays
    // steady and the warped audio moves against it.
    const auto sourceGrid = getSourceGrid();
    const model::BeatGrid grid(sourceGrid.getBpm(), toDisplay(sourceGrid.getFirstBeatSeconds()),
                               sourceGrid.getBeatsPerBar());
    const auto width = static_cast<float>(getWidth());
    if (width <= 0.0f)
        return;

    const auto pixelsPerSecond = static_cast<double>(width) / (viewEnd - viewStart);
    const auto pixelsPerBeat = static_cast<float>(grid.secondsPerBeat() * pixelsPerSecond);
    const auto beatsPerBar = grid.getBeatsPerBar();
    const auto pixelsPerBar = pixelsPerBeat * static_cast<float>(beatsPerBar);

    // Draw every beat if there's room, otherwise every bar, every 2 bars, 4...
    long long stepBeats = 1;
    if (pixelsPerBeat < minGridLineSpacing)
    {
        stepBeats = beatsPerBar;
        while (static_cast<float>(stepBeats) * pixelsPerBeat < minGridLineSpacing)
            stepBeats *= 2;
    }

    long long labelEveryBars = 1;
    while (static_cast<float>(labelEveryBars) * pixelsPerBar < minBarLabelSpacing)
        labelEveryBars *= 2;

    const auto step = static_cast<double>(stepBeats);
    const auto first = static_cast<long long>(std::ceil(grid.secondsToBeat(viewStart) / step));
    const auto last = static_cast<long long>(std::floor(grid.secondsToBeat(viewEnd) / step));

    const auto ruler = getRulerArea().toFloat();
    const auto wave = getWaveArea().toFloat();
    g.setFont(theme::font(10.0f));

    for (auto i = first; i <= last; ++i)
    {
        const auto beat = i * stepBeats;
        const auto x = std::round(displayToX(grid.beatToSeconds(static_cast<double>(beat))));
        const bool isBar = positiveMod(beat, beatsPerBar) == 0;

        g.setColour(isBar ? theme::gridBar : theme::gridBeat);
        g.fillRect(x, wave.getY(), 1.0f, wave.getHeight());

        if (!isBar)
            continue;

        // Ruler tick + bar number ("1" is drawn by the first-beat marker instead).
        const auto bar = beat / beatsPerBar;
        g.setColour(theme::textDim);
        g.fillRect(x, ruler.getBottom() - 5.0f, 1.0f, 4.0f);
        if (bar != 0 && positiveMod(bar, labelEveryBars) == 0)
        {
            g.setColour(theme::text.withAlpha(0.8f));
            g.drawText(juce::String(bar + 1),
                       juce::Rectangle<float>(x + 3.0f, ruler.getY(), 40.0f, ruler.getHeight() - 1.0f),
                       juce::Justification::centredLeft, false);
        }
    }
}

void SampleEditor::paintRegion(juce::Graphics& g, const model::Clip& clip) const
{
    const auto wave = getWaveArea();
    const auto waveArea = wave.reduced(0, 3).withTrimmedBottom(scrollIndicatorHeight);
    const auto x0 = secondsToX(clip.sourceStartSeconds), x1 = secondsToX(clip.sourceEndSeconds);
    const auto top = static_cast<float>(wave.getY()), height = static_cast<float>(wave.getHeight());

    // Waveform inside the region in the clip colour.
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(juce::Rectangle<float>(x0, top, x1 - x0, height).getSmallestIntegerContainer());
        g.setColour(clip.colour);
        drawWaveform(g, waveArea);
    }

    // Dim everything outside the region.
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillRect(juce::Rectangle<float>(0.0f, top, juce::jmax(0.0f, x0), height));
    g.fillRect(juce::Rectangle<float>(x1, top, juce::jmax(0.0f, static_cast<float>(getWidth()) - x1), height));

    // Start / end handles: a line plus a small flag pointing into the region.
    const auto handleColour = clip.colour.brighter(0.2f);
    g.setColour(handleColour);
    g.fillRect(juce::Rectangle<float>(x0 - 0.5f, top, 1.5f, height));
    g.fillRect(juce::Rectangle<float>(x1 - 1.0f, top, 1.5f, height));

    constexpr float flagW = 7.0f, flagH = 9.0f;
    // A warped clip's top edge holds its warp markers, so its flags go to the bottom.
    const auto flagTop =
        WarpMarkerLayout::drawsWarped(&clip) ? top + height - flagH - static_cast<float>(scrollIndicatorHeight) : top;
    juce::Path flagPath;
    flagPath.addTriangle(x0, flagTop, x0 + flagW, flagTop + flagH * 0.5f, x0, flagTop + flagH);
    flagPath.addTriangle(x1, flagTop, x1 - flagW, flagTop + flagH * 0.5f, x1, flagTop + flagH);
    g.fillPath(flagPath);
}

void SampleEditor::paintFirstBeatMarker(juce::Graphics& g) const
{
    const auto x = secondsToX(getSourceGrid().getFirstBeatSeconds());
    if (x < -firstBeatLabelWidth || x > static_cast<float>(getWidth()) + 6.0f)
        return;

    const auto ruler = getRulerArea().toFloat();
    const auto wave = getWaveArea().toFloat();

    // Line through the waveform.
    g.setColour(theme::accent.withAlpha(0.7f));
    g.fillRect(x - 0.5f, wave.getY(), 1.0f, wave.getHeight());

    // Downward triangle at the ruler's bottom edge, with a "1.1.1" tag beside it.
    juce::Path tri;
    tri.addTriangle(x - 5.0f, ruler.getY() + 3.0f, x + 5.0f, ruler.getY() + 3.0f, x, ruler.getBottom());
    g.setColour(theme::accent);
    g.fillPath(tri);

    const auto label =
        juce::Rectangle<float>(x + 6.0f, ruler.getY() + 2.0f, firstBeatLabelWidth - 4.0f, ruler.getHeight() - 5.0f);
    g.fillRoundedRectangle(label, theme::cornerRadius);
    g.setColour(theme::textOnAccent);
    g.setFont(theme::font(10.0f, true));
    g.drawText("1.1.1", label, juce::Justification::centred, false);
}

void SampleEditor::paintWarpGuides(juce::Graphics& g, const model::Clip& clip) const
{
    const auto* beats = WarpMarkerLayout::beatsFor(edit, editorState, clip.sourceId);
    if (beats == nullptr)
        return;

    const auto wave = getWaveArea().withTrimmedBottom(scrollIndicatorHeight).toFloat();
    const auto from = fromDisplay(viewStart), to = fromDisplay(viewEnd);
    const auto visible = [&](const std::vector<double>& times)
    {
        return std::make_pair(std::lower_bound(times.begin(), times.end(), from),
                              std::upper_bound(times.begin(), times.end(), to));
    };

    // Transients: faint lines through the waveform, if they aren't too dense to read.
    const auto [firstTransient, endTransient] = visible(beats->transients);
    if (std::distance(firstTransient, endTransient) < getWidth() / 4)
    {
        g.setColour(theme::warpTransient);
        for (auto it = firstTransient; it != endTransient; ++it)
            g.fillRect(juce::Rectangle<float>(std::round(secondsToX(*it)), wave.getY(), 1.0f, wave.getHeight()));
    }

    // Detected beats: small ticks in the marker band, where auto-warp would pin them.
    const auto [firstBeat, endBeat] = visible(beats->beats);
    if (std::distance(firstBeat, endBeat) < getWidth() / 3)
    {
        g.setColour(theme::warpBeatGuide);
        const auto tickHeight = static_cast<float>(theme::warpMarkerStripHeight) * 0.5f;
        for (auto it = firstBeat; it != endBeat; ++it)
            g.fillRect(juce::Rectangle<float>(std::round(secondsToX(*it)), wave.getY(), 1.0f, tickHeight));
    }
}

void SampleEditor::paintWarpMarkers(juce::Graphics& g, const model::Clip& clip) const
{
    const auto wave = getWaveArea().withTrimmedBottom(scrollIndicatorHeight).toFloat();
    const auto width = static_cast<float>(getWidth());
    const auto w = theme::warpMarkerHandleWidth, h = theme::warpMarkerHandleHeight;

    for (std::size_t i = 0; i < clip.warpMarkers.size(); ++i)
    {
        const auto x = secondsToX(clip.warpMarkers[i].sourceSeconds);
        if (x < -w || x > width + w)
            continue;
        const bool active = (hoverMarker && *hoverMarker == i) || (dragTarget == Target::warpMarker && dragMarker == i);

        g.setColour(active ? theme::warpMarkerActive : theme::warpMarkerLine);
        g.fillRect(juce::Rectangle<float>(x - 0.5f, wave.getY(), 1.0f, wave.getHeight()));

        // A small tab on the top edge with a point at the marker, as in Ableton.
        juce::Path handle;
        const auto top = wave.getY();
        handle.startNewSubPath(x - w * 0.5f, top);
        handle.lineTo(x + w * 0.5f, top);
        handle.lineTo(x + w * 0.5f, top + h * 0.55f);
        handle.lineTo(x, top + h);
        handle.lineTo(x - w * 0.5f, top + h * 0.55f);
        handle.closeSubPath();
        g.setColour(active ? theme::warpMarkerActive : theme::warpMarker);
        g.fillPath(handle);
    }
}

void SampleEditor::paintScrollIndicator(juce::Graphics& g) const
{
    // In display seconds, so it matches the view.
    const auto first = toDisplay(0.0);
    const auto length = toDisplay(getSourceLength()) - first;
    if (length <= 0.0 || (viewEnd - viewStart) >= length - 1.0e-6)
        return; // fully zoomed out: nothing to show

    const auto width = static_cast<double>(getWidth());
    const auto bar = getLocalBounds().removeFromBottom(scrollIndicatorHeight).toFloat();
    const auto x0 = static_cast<float>((viewStart - first) / length * width);
    const auto x1 = static_cast<float>((viewEnd - first) / length * width);
    g.setColour(theme::control);
    g.fillRect(bar);
    g.setColour(theme::textDim);
    g.fillRect(bar.withX(x0).withWidth(juce::jmax(4.0f, x1 - x0)));
}

//==============================================================================================
// Mouse
SampleEditor::Target SampleEditor::hitTestTarget(juce::Point<float> p) const
{
    if (getSource() == nullptr)
        return Target::none;

    const auto firstBeatX = secondsToX(getSourceGrid().getFirstBeatSeconds());
    if (p.y < static_cast<float>(rulerHeight))
    {
        if (p.x >= firstBeatX - 6.0f && p.x <= firstBeatX + firstBeatLabelWidth)
            return Target::firstBeat;
        return Target::scroll;
    }

    if (warpMarkerAt(p))
        return Target::warpMarker;

    if (const auto* clip = getClip())
    {
        const auto dStart = std::abs(p.x - secondsToX(clip->sourceStartSeconds));
        const auto dEnd = std::abs(p.x - secondsToX(clip->sourceEndSeconds));
        const auto hit = static_cast<float>(handleHitPixels);
        if (dStart <= hit || dEnd <= hit)
            return dStart <= dEnd ? Target::clipStart : Target::clipEnd;
    }

    return Target::scroll;
}

void SampleEditor::updateCursor(Target t)
{
    switch (t)
    {
        case Target::clipStart:
        case Target::clipEnd:
        case Target::firstBeat:
        case Target::warpMarker: setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); break;
        case Target::scroll:
        case Target::none: setMouseCursor(juce::MouseCursor::NormalCursor); break;
    }
}

std::optional<std::size_t> SampleEditor::warpMarkerAt(juce::Point<float> p) const
{
    const auto* clip = getClip();
    if (!WarpMarkerLayout::drawsWarped(clip))
        return std::nullopt;
    // The handles sit in a band at the top of the waveform.
    const auto top = static_cast<float>(getWaveArea().getY());
    if (p.y < top || p.y > top + static_cast<float>(theme::warpMarkerStripHeight))
        return std::nullopt;
    return WarpMarkerLayout::markerNear(
        clip->warpMarkers, [this](double seconds) { return secondsToX(seconds); }, p.x, theme::warpMarkerGrabPx);
}

void SampleEditor::mouseMove(const juce::MouseEvent& e)
{
    const auto marker = warpMarkerAt(e.position);
    if (marker != hoverMarker)
    {
        hoverMarker = marker;
        repaint(); // the handle and its line
    }
    updateCursor(hitTestTarget(e.position));
}

void SampleEditor::mouseExit(const juce::MouseEvent&)
{
    if (hoverMarker)
    {
        hoverMarker.reset();
        repaint();
    }
}

void SampleEditor::paintProblemRegions(juce::Graphics& g) const
{
    const auto* regions = restoreRegions != nullptr ? restoreRegions->find(getSourceFile()) : nullptr;
    if (regions == nullptr)
        return;
    const auto wave = getWaveArea().withTrimmedBottom(scrollIndicatorHeight).toFloat();
    const auto markerHeight = static_cast<float>(theme::restoreMarkerHeight);
    for (const auto& [from, to] : *regions)
    {
        const auto x1 = juce::jmax(wave.getX(), secondsToX(static_cast<double>(from)));
        const auto x2 = juce::jmin(wave.getRight(), secondsToX(static_cast<double>(to)));
        if (x2 < wave.getX() || x1 > wave.getRight())
            continue;
        const auto width = juce::jmax(2.0f, x2 - x1);
        g.setColour(theme::restoreMarkerFill);
        g.fillRect(juce::Rectangle<float>(x1, wave.getY(), width, wave.getHeight()));
        g.setColour(theme::restoreMarker);
        g.fillRect(juce::Rectangle<float>(x1, wave.getBottom() - markerHeight, width, markerHeight));
    }
}

std::optional<double> SampleEditor::problemMarkerAt(juce::Point<float> p) const
{
    if (restoreRegions == nullptr)
        return std::nullopt;
    const auto wave = getWaveArea().withTrimmedBottom(scrollIndicatorHeight).toFloat();
    if (p.y < wave.getBottom() - static_cast<float>(theme::restoreMarkerHitPx) || p.y > wave.getBottom() + 2.0f)
        return std::nullopt;
    const auto seconds = xToSeconds(p.x);
    const auto tolerance = std::abs(xToSeconds(p.x + 3.0f) - seconds);
    if (const auto region = restoreRegions->regionAt(getSourceFile(), seconds, tolerance))
        return static_cast<double>(region->first);
    return std::nullopt;
}

void SampleEditor::mouseDown(const juce::MouseEvent& e)
{
    // Right-click: the warp-marker menu.
    if (e.mods.isPopupMenu())
    {
        dragTarget = Target::none;
        if (getClip() != nullptr && e.position.y >= static_cast<float>(rulerHeight))
            showWarpMenu(warpMarkerAt(e.position));
        return;
    }

    // A problem-region marker: the playhead goes there, on the focused clip (if it plays that part).
    if (const auto marker = problemMarkerAt(e.position))
    {
        if (const auto* clip = getClip();
            clip != nullptr && *marker < clip->sourceEndSeconds && *marker >= clip->sourceStartSeconds - 1.0)
        {
            const auto beat = edit.sourceSecondsToClipBeat(*clip, juce::jmax(*marker, clip->sourceStartSeconds));
            editorState.setInsertMarkerBeats(beat);
            engine.setPositionBeats(beat);
            dragTarget = Target::none;
            return;
        }
    }

    dragTarget = hitTestTarget(e.position);
    dragStartSeconds = xToSeconds(e.position.x);
    dragStartDisplay = xToDisplay(e.position.x);
    dragViewStart = viewStart;
    dragViewEnd = viewEnd;

    const auto* clip = getClip();

    switch (dragTarget)
    {
        case Target::clipStart:
        case Target::clipEnd:
            if (clip == nullptr)
            {
                dragTarget = Target::none;
                return;
            }
            dragStartValue = dragTarget == Target::clipStart ? clip->sourceStartSeconds : clip->sourceEndSeconds;
            dragOtherEdge = dragTarget == Target::clipStart ? clip->sourceEndSeconds : clip->sourceStartSeconds;
            edit.beginGesture("Change Clip Region");
            inGesture = true;
            break;

        case Target::firstBeat:
            dragStartValue = getSourceGrid().getFirstBeatSeconds();
            edit.beginGesture("Move First Beat");
            inGesture = true;
            break;

        case Target::warpMarker:
        {
            const auto marker = warpMarkerAt(e.position);
            if (clip == nullptr || !marker)
            {
                dragTarget = Target::none;
                return;
            }
            dragMarker = *marker;
            dragClip = *clip;
            dragSlidesAudio = e.mods.isAltDown();
            edit.beginGesture("Move Warp Marker");
            inGesture = true;
            repaint();
            break;
        }

        case Target::scroll:
        case Target::none: break;
    }

    updateCursor(dragTarget);
}

void SampleEditor::mouseDrag(const juce::MouseEvent& e)
{
    const auto grid = getSourceGrid();

    switch (dragTarget)
    {
        case Target::clipStart:
        case Target::clipEnd:
        {
            if (getClip() == nullptr)
                return;

            auto t = dragStartValue + (xToSeconds(e.position.x) - dragStartSeconds);
            const auto division = editorState.getSnapDivisionBeats();
            if (!e.mods.isCommandDown() && division > 0.0)
                t = grid.snap(t, division);
            // Don't let the dragged edge cross the other one (the model enforces a minimum length).
            t = dragTarget == Target::clipStart ? juce::jmin(t, dragOtherEdge - 0.001)
                                                : juce::jmax(t, dragOtherEdge + 0.001);
            t = juce::jlimit(0.0, getSourceLength(), t);

            if (dragTarget == Target::clipStart)
                edit.setClipSourceRange(*clipId, t, dragOtherEdge);
            else
                edit.setClipSourceRange(*clipId, dragOtherEdge, t);
            break;
        }

        case Target::firstBeat:
        {
            // Shift for fine adjustment, like the number boxes.
            const auto fine = e.mods.isShiftDown() ? 0.1 : 1.0;
            const auto t = dragStartValue + (xToSeconds(e.position.x) - dragStartSeconds) * fine;
            if (const auto* source = getSource())
                edit.setSourceGrid(source->id, grid.getBpm(),
                                   juce::jlimit(-grid.secondsPerBar(), getSourceLength(), t));
            break;
        }

        case Target::warpMarker:
        {
            if (!clipId || !dragClip || dragMarker >= dragClip->warpMarkers.size())
                return;
            // Measured on the clip as it was at mouse-down, so the marker follows the pointer exactly.
            const auto timing = edit.getClipTiming();
            const auto& before = *dragClip;
            const auto& marker = before.warpMarkers[dragMarker];
            const auto secondsPerBeat = timing.sourceSecondsPerBeat(before);
            const auto moved = xToDisplay(e.position.x) - dragStartDisplay; // display seconds
            const auto index = static_cast<int>(dragMarker);
            if (dragSlidesAudio)
            {
                // Alt: the marker keeps its beat and the audio slides under it with the pointer.
                const auto source = timing.warpBeatToSourceSeconds(before, marker.beat - moved / secondsPerBeat);
                edit.moveWarpMarkerSource(*clipId, index, source);
            }
            else
            {
                // Its beat moves with the pointer, on the grid while quantise is on (Cmd: freely).
                auto beat = timing.sourceSecondsToBeat(before, marker.sourceSeconds) + moved / secondsPerBeat;
                if (!e.mods.isCommandDown())
                    beat = editorState.snap(beat);
                edit.moveWarpMarkerToBeat(*clipId, index, beat);
            }
            break;
        }

        case Target::scroll:
        {
            const auto secondsPerPixel =
                (dragViewEnd - dragViewStart) / juce::jmax(1.0, static_cast<double>(getWidth()));
            const auto delta = static_cast<double>(e.getDistanceFromDragStartX()) * secondsPerPixel;
            setViewRange(dragViewStart - delta, dragViewEnd - delta);
            break;
        }

        case Target::none: break;
    }
}

void SampleEditor::mouseUp(const juce::MouseEvent& e)
{
    if (inGesture)
    {
        inGesture = false;
        edit.endGesture();
    }
    dragTarget = Target::none;
    dragClip.reset();
    updateCursor(hitTestTarget(e.position));
    repaint();
}

void SampleEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    // Shift+double-click zooms to fit; so does a double-click on the ruler or on an unwarped clip,
    // which can't take markers.
    const auto* clip = getClip();
    if (e.mods.isShiftDown() || e.position.y < static_cast<float>(rulerHeight) || !WarpMarkerLayout::drawsWarped(clip))
    {
        zoomToFit();
        return;
    }
    if (warpMarkerAt(e.position))
        return;

    // A new warp marker under the pointer, on a transient if one is near.
    auto seconds = juce::jlimit(0.0, getSourceLength(), xToSeconds(e.position.x));
    if (const auto* beats = WarpMarkerLayout::beatsFor(edit, editorState, clip->sourceId))
    {
        const auto tolerance = std::abs(xToSeconds(e.position.x + theme::warpTransientSnapPx) - seconds);
        seconds = WarpMarkerLayout::snapToTransient(seconds, beats->transients, tolerance);
    }
    edit.addWarpMarker(clip->id, seconds);
}

bool SampleEditor::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const auto isZ = juce::CharacterFunctions::toLowerCase(key.getTextCharacter()) == 'z' ||
                     juce::CharacterFunctions::toLowerCase(static_cast<juce::juce_wchar>(key.getKeyCode())) == 'z';
    if (isZ && mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown())
    {
        zoomToFit();
        return true;
    }
    return false;
}

juce::String SampleEditor::getTooltip()
{
    const auto* clip = getClip();
    if (clip == nullptr)
        return {};
    if (hoverMarker)
        return "Warp marker: drag to move its beat (the audio stretches either side; Cmd to move it off the grid), "
               "Alt-drag to slide the audio under it, right-click to delete it";
    if (WarpMarkerLayout::drawsWarped(clip))
        return "Sample editor: double-click to add a warp marker, right-click to Auto-Warp from the beats or clear "
               "the markers. Drag the region handles or the 1.1.1 marker; Cmd+wheel zooms, Shift+double-click or "
               "Shift+Z zooms to fit";
    return "Sample editor: drag the region handles or the 1.1.1 marker; Cmd+wheel zooms, double-click or Shift+Z "
           "zooms to fit. Right-click to Auto-Warp the clip from its beats";
}

void SampleEditor::showWarpMenu(std::optional<std::size_t> marker)
{
    const auto* clip = getClip();
    if (clip == nullptr || !clipId)
        return;
    const auto id = *clipId;
    juce::Component::SafePointer<SampleEditor> safe(this);
    juce::PopupMenu menu;

    if (marker && WarpMarkerLayout::drawsWarped(clip))
    {
        const auto index = static_cast<int>(*marker);
        menu.addItem("Delete Warp Marker", true, false,
                     [safe, id, index]
                     {
                         if (safe != nullptr)
                             safe->edit.removeWarpMarker(id, index);
                     });
    }
    else
    {
        const auto* source = getSource();
        const bool tempoKnown = source != nullptr && source->bpm > 0.0;
        const auto beatsPerBar = edit.getBeatGrid().getBeatsPerBar();
        menu.addItem("Auto-Warp from Beats", tempoKnown, false,
                     [safe, id, beatsPerBar]
                     {
                         if (safe != nullptr)
                             WarpMarkerLayout::autoWarp(safe->edit, safe->editorState, id, beatsPerBar);
                     });
        menu.addItem("Auto-Warp Every Beat (Heavy Drift)", tempoKnown, false,
                     [safe, id]
                     {
                         if (safe != nullptr)
                             WarpMarkerLayout::autoWarp(safe->edit, safe->editorState, id, 1);
                     });
        menu.addItem("Clear Warp Markers", !clip->warpMarkers.empty(), false,
                     [safe, id]
                     {
                         if (safe != nullptr)
                             safe->edit.clearWarpMarkers(id);
                     });
        menu.addSeparator();
        menu.addItem("Zoom to Fit", true, false,
                     [safe]
                     {
                         if (safe != nullptr)
                             safe->zoomToFit();
                     });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
}

void SampleEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto span = viewEnd - viewStart;

    if (e.mods.isCommandDown())
    {
        // Cmd+wheel zooms around the pointer; wheel up zooms in.
        const auto amount =
            static_cast<double>(std::abs(wheel.deltaY) > std::abs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX);
        zoomAround(xToDisplay(e.position.x), std::exp(-amount * 2.0));
        return;
    }

    // Plain wheel / two-finger swipe scrolls horizontally.
    auto amount = static_cast<double>(std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY);
    if (wheel.isReversed)
        amount = -amount;
    const auto shift = -amount * span * 0.5;
    setViewRange(viewStart + shift, viewEnd + shift);
}

void SampleEditor::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    if (scaleFactor > 0.0f)
        zoomAround(xToDisplay(e.position.x), 1.0 / static_cast<double>(scaleFactor));
}

//==============================================================================================
// Playhead
std::optional<double> SampleEditor::computePlayheadSeconds() const
{
    if (!clipId || !engine.isPlaying())
        return std::nullopt;

    const auto beat = engine.getPositionBeats();
    const auto* track = edit.findTrackOfClip(*clipId);
    const auto trackIndex = track != nullptr ? edit.indexOfTrack(track->id) : std::nullopt;
    const auto* clip = trackIndex ? edit.clipAt(*trackIndex, beat) : nullptr;
    if (clip == nullptr || clip->id != *clipId)
        return std::nullopt;

    return edit.clipBeatToSourceSeconds(*clip, beat);
}

void SampleEditor::timerCallback()
{
    if (!isShowing())
        return;

    const auto next = computePlayheadSeconds();
    const auto oldX = playheadSeconds ? juce::roundToInt(secondsToX(*playheadSeconds)) : -1000;
    const auto newX = next ? juce::roundToInt(secondsToX(*next)) : -1000;
    const bool visibilityChanged = next.has_value() != playheadSeconds.has_value();
    playheadSeconds = next;

    if (!visibilityChanged && oldX == newX)
        return;

    // Repaint only the columns the playhead left and entered.
    if (oldX > -1000)
        repaint(oldX - 2, 0, 4, getHeight());
    if (newX > -1000)
        repaint(newX - 2, 0, 4, getHeight());
}

} // namespace gedit::ui
