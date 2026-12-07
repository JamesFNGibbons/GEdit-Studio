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

#include "ClipLane.h"

#include "Engine/AudioEngine.h"
#include "UI/Mixer/TrackMixControls.h"
#include "UI/SourceThumbnails.h"

namespace gedit::ui
{

namespace
{
constexpr float edgeGrabPx = 5.0f;          // trim handle reach either side of a clip edge
constexpr int dragThresholdPx = 3;          // movement before a click becomes a drag
constexpr double minClipBeats = 1.0 / 64.0; // mirrors Edit's own minimum clip length

bool nearlyMultiple(double value, double step)
{
    const auto r = value / step;
    return std::abs(r - std::round(r)) < 1.0e-6;
}

enum MenuIds
{
    menuSplit = 1,
    menuDelete,
    menuRename,
    menuResetGain,
    menuColourBase = 100
};
} // namespace

ClipLane::ClipLane(model::Edit& e, model::EditorState& s, TimelineZoom& z, engine::AudioEngine& eng,
                   SourceThumbnails& thumbs)
    : TimelineStrip(e, s, z),
      engine(eng),
      thumbnails(thumbs)
{
    setOpaque(true);
}

ClipLane::~ClipLane() = default;

void ClipLane::setLayout(const TrackLayout& newLayout, int newScrollY)
{
    layout = newLayout;
    scrollY = newScrollY;
    repaint();
}

void ClipLane::setDropIndicator(std::optional<int> contentY, std::optional<double> beat, std::optional<int> intoTrack)
{
    if (!contentY)
        intoTrack.reset();
    if (contentY != dropLineY || intoTrack != dropIntoTrack || beat.has_value() != dropBeat.has_value() ||
        (beat && dropBeat && !juce::approximatelyEqual(*beat, *dropBeat)))
    {
        dropLineY = contentY;
        dropBeat = beat;
        dropIntoTrack = intoTrack;
        repaint();
    }
}

juce::Rectangle<int> ClipLane::getTrackBounds(int i) const
{
    return {0, layout.getTop(i) - scrollY, getWidth(), layout.getHeight(i)};
}

double ClipLane::clipSourceLength(const model::Clip& c) const
{
    const auto* source = edit.findSourceOfClip(c);
    return source != nullptr ? source->lengthSeconds : c.sourceEndSeconds;
}

// =============================================================================================
// Painting
// =============================================================================================

void ClipLane::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    const auto clipBounds = g.getClipBounds();
    const auto& tracks = edit.getTracks();
    const auto numTracks = juce::jmin(layout.size(), static_cast<int>(tracks.size()));

    // Empty area below the tracks, where new tracks are dropped.
    g.fillAll(theme::panel);

    const auto& selection = editorState.getSelectedClips();
    const bool moving = drag == Drag::move && dragStarted;
    const bool trimming = (drag == Drag::trimStart || drag == Drag::trimEnd) && dragStarted;

    for (int i = 0; i < numTracks; ++i)
    {
        const auto area = getTrackBounds(i);
        if (!area.intersects(clipBounds))
            continue;

        paintGrid(g, area);

        // Clips that aren't being dragged.
        for (const auto& c : tracks[static_cast<size_t>(i)].clips)
        {
            if (moving && movingIds.contains(c.id) && !copyDrag)
            {
                paintGhost(g, c, area);
                continue;
            }
            if (trimming && c.id == dragClipId)
                continue;
            paintClip(g, c, c.timelineStartBeats, selection.contains(c.id), area);
        }

        g.setColour(theme::outline);
        g.fillRect(area.withTop(area.getBottom() - 1));
    }

    // Dragged clips on top, at their previewed positions.
    if (moving)
    {
        for (int i = 0; i < numTracks; ++i)
        {
            const auto target = juce::jlimit(0, numTracks - 1, i + moveTrackDelta);
            for (const auto& c : tracks[static_cast<size_t>(i)].clips)
                if (movingIds.contains(c.id))
                    paintClip(g, c, c.timelineStartBeats + moveDelta, true, getTrackBounds(target));
        }
    }
    else if (trimming)
    {
        if (const auto* t = edit.findTrackOfClip(dragClipId))
            if (const auto index = edit.indexOfTrack(t->id); index && *index < numTracks)
                paintClip(g, trimPreview, trimPreview.timelineStartBeats, true, getTrackBounds(*index));
    }

    paintTimeSelection(g);

    if (numTracks == 0)
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawText("Drop audio files here", bounds, juce::Justification::centred, false);
    }

    const auto tracksBottom = static_cast<float>(numTracks > 0 ? layout.tracksHeight - scrollY : 0);
    drawPositionLine(g, 0.0f, juce::jmin(static_cast<float>(getHeight()), tracksBottom));

    // The empty track a dragged file would go on.
    if (dropLineY && dropIntoTrack && *dropIntoTrack < numTracks)
    {
        const auto area = getTrackBounds(*dropIntoTrack).toFloat();
        g.setColour(theme::accent.withAlpha(0.12f));
        g.fillRect(area);
        g.setColour(theme::accent);
        g.drawRect(area, 2.0f);
        if (dropBeat)
        {
            const auto x = zoom.beatToXf(*dropBeat);
            g.fillRect(juce::Rectangle<float>(x - 1.0f, area.getY(), 2.0f, area.getHeight()));
        }
    }
    // Where a dragged file would become a new track.
    else if (dropLineY)
    {
        const auto y = static_cast<float>(*dropLineY - scrollY);
        g.setColour(theme::accent.withAlpha(0.06f));
        g.fillRect(bounds);
        g.setColour(theme::accent);
        g.fillRect(juce::Rectangle<float>(0.0f, y - 1.0f, static_cast<float>(getWidth()), 2.0f));
        if (dropBeat)
        {
            const auto x = zoom.beatToXf(*dropBeat);
            g.fillRect(juce::Rectangle<float>(x - 1.0f, y - 8.0f, 2.0f, 16.0f));
        }
    }
}

void ClipLane::paintTimeSelection(juce::Graphics& g) const
{
    const auto& sel = editorState.getTimeSelection();
    if (!sel)
        return;

    const auto x1 = zoom.beatToXf(sel->start);
    const auto x2 = zoom.beatToXf(sel->end);
    if (x2 < 0.0f || x1 > static_cast<float>(getWidth()))
        return;

    // Time edits act on every track, so the selection shows on all of them; the tracks the drag
    // spanned (the selected tracks) are highlighted more strongly.
    const auto& tracks = edit.getTracks();
    const bool anySelected = !editorState.getSelectedTracks().isEmpty();
    for (int i = 0; i < juce::jmin(layout.size(), static_cast<int>(tracks.size())); ++i)
    {
        const bool strong = !anySelected || editorState.isTrackSelected(tracks[static_cast<size_t>(i)].id);
        const auto area = getTrackBounds(i).toFloat();
        const auto r = juce::Rectangle<float>(x1, area.getY(), x2 - x1, area.getHeight() - 1.0f);
        g.setColour(strong ? theme::selection : theme::selection.withMultipliedAlpha(0.35f));
        g.fillRect(r);
        g.setColour(theme::selection.withAlpha(strong ? 0.6f : 0.25f));
        g.fillRect(r.withWidth(1.0f));
        g.fillRect(r.withLeft(r.getRight() - 1.0f));
    }
}

void ClipLane::paintGrid(juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto clip = g.getClipBounds().getIntersection(area);
    if (clip.isEmpty())
        return;

    const auto top = static_cast<float>(area.getY());
    const auto height = static_cast<float>(area.getHeight());
    const auto levels =
        GridLevels::compute(zoom, edit.getBeatGrid().getBeatsPerBar(), editorState.getGridDivisionBeats());
    const auto bpb = static_cast<double>(levels.beatsPerBar);
    const auto b0 = juce::jmax(0.0, zoom.xToBeat(clip.getX() - 1));
    const auto b1 = zoom.xToBeat(clip.getRight() + 1);

    // Alternate shading per labelled bar group, like Ableton.
    const auto groupBeats = bpb * levels.barsPerLabel;
    for (auto grp = std::floor(b0 / groupBeats); grp * groupBeats <= b1; grp += 1.0)
    {
        const auto x1 = zoom.beatToXf(grp * groupBeats);
        const auto x2 = zoom.beatToXf((grp + 1.0) * groupBeats);
        const bool odd = (static_cast<juce::int64>(grp) & 1) != 0;
        g.setColour(odd ? theme::laneBackgroundAlt : theme::laneBackground);
        g.fillRect(juce::Rectangle<float>(x1, top, x2 - x1, height));
    }

    if (levels.subStep > 0.0)
    {
        g.setColour(theme::gridSub);
        for (auto b = std::ceil(b0 / levels.subStep) * levels.subStep; b <= b1; b += levels.subStep)
            if (!nearlyMultiple(b, 1.0))
                g.fillRect(juce::Rectangle<float>(zoom.beatToXf(b), top, 1.0f, height));
    }

    if (levels.showBeats)
    {
        g.setColour(theme::gridBeat);
        for (auto b = std::ceil(b0); b <= b1; b += 1.0)
            if (!nearlyMultiple(b, bpb))
                g.fillRect(juce::Rectangle<float>(zoom.beatToXf(b), top, 1.0f, height));
    }

    const auto barStep = levels.showBarLines ? bpb : groupBeats;
    g.setColour(theme::gridBar);
    for (auto b = std::ceil(b0 / barStep) * barStep; b <= b1; b += barStep)
        g.fillRect(juce::Rectangle<float>(zoom.beatToXf(b), top, 1.0f, height));
}

void ClipLane::paintClip(juce::Graphics& g, const model::Clip& c, double displayStart, bool selected,
                         juce::Rectangle<int> trackArea) const
{
    const auto spb = edit.secondsPerBeat();
    const auto displayEnd = displayStart + c.getSourceLengthSeconds() / spb;
    const auto clipBounds = g.getClipBounds();

    const auto x1 = zoom.beatToX(displayStart);
    const auto x2 = zoom.beatToX(displayEnd);
    if (x2 < clipBounds.getX() - 2 || x1 > clipBounds.getRight() + 2)
        return;

    // Clamp to just outside the view so very long clips don't produce huge coordinates.
    const auto w = static_cast<double>(getWidth());
    const auto left = static_cast<float>(juce::jmax(x1, -8.0));
    const auto right = static_cast<float>(juce::jmin(x2, w + 8.0));

    // 1 px gap on the right keeps adjacent clips visibly separate; 1 px gap above the track line.
    auto r =
        juce::Rectangle<float>(left, static_cast<float>(trackArea.getY()) + 1.0f, juce::jmax(1.0f, right - left - 1.0f),
                               static_cast<float>(trackArea.getHeight()) - 3.0f);
    const auto radius = theme::cornerRadius;

    const auto titleColour = selected ? c.colour.brighter(0.35f) : c.colour;
    const auto bodyColour = c.colour.withMultipliedSaturation(0.45f).withMultipliedBrightness(selected ? 0.9f : 0.78f);
    const auto waveColour = c.colour.withMultipliedSaturation(1.1f).darker(1.6f);

    g.setColour(bodyColour);
    g.fillRoundedRectangle(r, radius);

    auto title = r.withHeight(static_cast<float>(theme::clipTitleHeight));
    g.setColour(titleColour);
    g.fillRoundedRectangle(title, radius);
    g.fillRect(title.withTrimmedTop(radius)); // square off the title's bottom corners

    // Waveform: only the part of the clip that is on screen / being repainted.
    const auto body = r.withTrimmedTop(static_cast<float>(theme::clipTitleHeight)).reduced(0.0f, 2.0f);
    const auto wx1 = juce::jmax(static_cast<double>(body.getX()), static_cast<double>(clipBounds.getX() - 2));
    const auto wx2 = juce::jmin(static_cast<double>(body.getRight()), static_cast<double>(clipBounds.getRight() + 2));
    if (wx2 > wx1 && body.getHeight() > 4.0f)
    {
        if (const auto* source = edit.findSourceOfClip(c))
        {
            const auto ix1 = static_cast<int>(std::floor(wx1));
            const auto ix2 = static_cast<int>(std::ceil(wx2));
            const auto s1 = c.sourceStartSeconds + (zoom.xToBeat(ix1) - displayStart) * spb;
            const auto s2 = c.sourceStartSeconds + (zoom.xToBeat(ix2) - displayStart) * spb;
            const auto gain =
                juce::jlimit(0.05f, 64.0f, juce::Decibels::decibelsToGain(c.gainDb) * editorState.getWaveformZoom());

            g.setColour(waveColour);
            thumbnails.drawRange(
                g, source->file,
                juce::Rectangle<int>(ix1, static_cast<int>(body.getY()), ix2 - ix1, static_cast<int>(body.getHeight())),
                s1, s2, gain);
        }
    }

    // Title text sticks to the left edge of the view when the clip starts off-screen.
    const auto textLeft = juce::jmax(title.getX(), 0.0f) + 4.0f;
    auto textArea = title.withLeft(textLeft).withRight(title.getRight() - 3.0f);
    if (textArea.getWidth() > 10.0f)
    {
        g.setColour(theme::textOnAccent);
        if (std::abs(c.gainDb) > 0.05f && textArea.getWidth() > 90.0f)
        {
            g.setFont(theme::font(10.0f));
            const auto gainText = (c.gainDb > 0.0f ? "+" : "") + juce::String(c.gainDb, 1) + " dB";
            g.drawText(gainText, textArea.removeFromRight(46.0f), juce::Justification::centredRight, false);
        }
        g.setFont(theme::font(11.0f, selected));
        g.drawText(c.name, textArea, juce::Justification::centredLeft, true);
    }

    if (selected)
    {
        g.setColour(theme::accent);
        g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.5f);
    }
    else
    {
        g.setColour(theme::outline.withAlpha(0.8f));
        g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
    }
}

void ClipLane::paintGhost(juce::Graphics& g, const model::Clip& c, juce::Rectangle<int> trackArea) const
{
    const auto r =
        juce::Rectangle<float>(zoom.beatToXf(c.timelineStartBeats), static_cast<float>(trackArea.getY()) + 1.0f,
                               zoom.beatToXf(edit.getClipEndBeats(c)) - zoom.beatToXf(c.timelineStartBeats),
                               static_cast<float>(trackArea.getHeight()) - 3.0f);
    if (r.getRight() < -8.0f || r.getX() > static_cast<float>(getWidth()) + 8.0f)
        return;
    const auto clamped =
        r.getIntersection(getLocalBounds().toFloat().expanded(8.0f, 0.0f).withY(r.getY()).withHeight(r.getHeight()));
    g.setColour(c.colour.withAlpha(0.12f));
    g.fillRoundedRectangle(clamped, theme::cornerRadius);
    g.setColour(c.colour.withAlpha(0.45f));
    g.drawRoundedRectangle(clamped.reduced(0.5f), theme::cornerRadius, 1.0f);
}

// =============================================================================================
// Hit testing
// =============================================================================================

ClipLane::Hit ClipLane::hitTestClips(juce::Point<float> p) const
{
    const auto& tracks = edit.getTracks();
    const auto trackIndex = layout.trackAt(toContentY(p.y));
    if (!trackIndex || *trackIndex >= static_cast<int>(tracks.size()))
        return {};

    Hit result;
    result.track = *trackIndex;

    const auto localY = static_cast<float>(toContentY(p.y) - layout.getTop(*trackIndex));
    const bool inTitle = localY < static_cast<float>(theme::clipTitleHeight) + 1.0f;
    const model::Clip* inside = nullptr;
    const model::Clip* edgeClip = nullptr;
    auto edgeZone = Zone::empty;
    auto bestDist = edgeGrabPx + 1.0f;

    for (const auto& c : tracks[static_cast<size_t>(*trackIndex)].clips)
    {
        const auto x1 = zoom.beatToXf(c.timelineStartBeats);
        const auto x2 = zoom.beatToXf(edit.getClipEndBeats(c));
        if (x2 < p.x - edgeGrabPx - 1.0f)
            continue;
        if (x1 > p.x + edgeGrabPx + 1.0f)
            break; // clips are sorted by start

        if (p.x >= x1 && p.x < x2)
            inside = &c;

        if (inTitle)
            continue;

        // Narrow clips get a smaller handle so the body stays clickable.
        const auto reach = juce::jmin(edgeGrabPx, (x2 - x1) / 3.0f);
        const auto dStart = std::abs(p.x - x1);
        const auto dEnd = std::abs(p.x - x2);

        // At a shared boundary prefer the edge of the clip the mouse is over.
        if (dStart <= reach && (dStart < bestDist || (juce::approximatelyEqual(dStart, bestDist) && p.x >= x1)))
        {
            bestDist = dStart;
            edgeClip = &c;
            edgeZone = Zone::trimStart;
        }
        if (dEnd <= reach && (dEnd < bestDist || (juce::approximatelyEqual(dEnd, bestDist) && p.x < x2)))
        {
            bestDist = dEnd;
            edgeClip = &c;
            edgeZone = Zone::trimEnd;
        }
    }

    if (edgeClip != nullptr)
    {
        result.zone = edgeZone;
        result.clip = edgeClip;
    }
    else if (inside != nullptr)
    {
        result.zone = inTitle ? Zone::title : Zone::body;
        result.clip = inside;
    }
    return result;
}

// =============================================================================================
// Mouse
// =============================================================================================

void ClipLane::mouseMove(const juce::MouseEvent& e)
{
    switch (hitTestClips(e.position).zone)
    {
        case Zone::trimStart:
        case Zone::trimEnd: setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); break;
        case Zone::title:
        case Zone::body:
        case Zone::empty: setMouseCursor(juce::MouseCursor::NormalCursor); break;
    }
}

void ClipLane::setPositionFromClick(double beat)
{
    editorState.setInsertMarkerBeats(beat);
    if (!engine.isPlaying())
        engine.setPositionBeats(beat);
}

void ClipLane::selectTrackSpan(int a, int b)
{
    const auto& tracks = edit.getTracks();
    juce::Array<juce::Uuid> ids;
    if (a >= 0 && b >= 0)
        for (int i = juce::jmin(a, b); i <= juce::jmax(a, b) && i < static_cast<int>(tracks.size()); ++i)
            ids.add(tracks[static_cast<size_t>(i)].id);
    editorState.setSelectedTracks(ids);
}

std::pair<int, int> ClipLane::movingTrackRange() const
{
    int lo = std::numeric_limits<int>::max(), hi = -1;
    for (const auto& id : movingIds)
        if (const auto* t = edit.findTrackOfClip(id))
            if (const auto index = edit.indexOfTrack(t->id))
            {
                lo = juce::jmin(lo, *index);
                hi = juce::jmax(hi, *index);
            }
    return hi < 0 ? std::pair<int, int>{0, 0} : std::pair<int, int>{lo, hi};
}

void ClipLane::mouseDown(const juce::MouseEvent& e)
{
    drag = Drag::none;
    dragStarted = false;
    beatAtDown = zoom.xToBeat(e.position.x);
    const auto hit = hitTestClips(e.position);
    const auto& tracks = edit.getTracks();
    const auto trackIdAt = [&](int index)
    {
        return index >= 0 && index < static_cast<int>(tracks.size()) ? tracks[static_cast<size_t>(index)].id
                                                                     : juce::Uuid::null();
    };

    if (e.mods.isPopupMenu())
    {
        if (hit.clip != nullptr)
        {
            if (!editorState.isSelected(hit.clip->id))
                editorState.selectClip(hit.clip->id);
            showClipMenu(*hit.clip, snapUnlessCmd(beatAtDown, e.mods));
        }
        else if (hit.track >= 0)
        {
            const auto trackId = trackIdAt(hit.track);
            juce::Component::SafePointer<ClipLane> safe(this);
            showTrackMenu(edit, editorState, trackId, *this,
                          [safe, trackId]
                          {
                              if (safe != nullptr && safe->onRenameTrack)
                                  safe->onRenameTrack(trackId);
                          });
        }
        else if (onDropAreaMenu)
        {
            onDropAreaMenu();
        }
        return;
    }

    beginDragAutoRepeat(40);

    switch (hit.zone)
    {
        case Zone::trimStart:
        case Zone::trimEnd:
        {
            if (!editorState.isSelected(hit.clip->id))
                editorState.selectClip(hit.clip->id);
            editorState.selectTrack(trackIdAt(hit.track));
            drag = hit.zone == Zone::trimStart ? Drag::trimStart : Drag::trimEnd;
            dragClipId = hit.clip->id;
            trimPreview = *hit.clip;
            return;
        }

        case Zone::title:
        {
            const auto& id = hit.clip->id;
            const bool modifier = e.mods.isShiftDown() || e.mods.isCommandDown();
            if (modifier && editorState.isSelected(id))
            {
                editorState.deselectClip(id); // toggle off, no drag
                return;
            }
            if (modifier)
                editorState.selectClip(id, true);
            else if (!editorState.isSelected(id))
                editorState.selectClip(id);

            editorState.setTimeSelection(std::nullopt);
            editorState.selectTrack(trackIdAt(hit.track));

            drag = Drag::move;
            dragClipId = id;
            dragClipStartAtDown = hit.clip->timelineStartBeats;
            dragTrackAtDown = hit.track;
            moveDelta = 0.0;
            moveTrackDelta = 0;
            copyDrag = false;
            movingIds.clearQuick();
            for (const auto& sel : editorState.getSelectedClips())
                if (edit.findClip(sel) != nullptr)
                    movingIds.add(sel);
            return;
        }

        case Zone::body:
        case Zone::empty:
        {
            drag = Drag::timeSelect;
            const auto beat = juce::jmax(0.0, snapUnlessCmd(beatAtDown, e.mods));
            const auto track = layout.nearestTrack(toContentY(e.position.y));

            if (e.mods.isShiftDown())
            {
                // Extend: keep the far end of the existing selection (or the insert marker) fixed.
                const auto& sel = editorState.getTimeSelection();
                if (sel)
                    selectionAnchor = std::abs(beat - sel->start) > std::abs(beat - sel->end) ? sel->start : sel->end;
                else
                    selectionAnchor = editorState.getInsertMarkerBeats();

                // ...and the first selected track.
                selectionTrackAnchor = track;
                if (const auto first = editorState.getSelectedTrack())
                    selectionTrackAnchor = edit.indexOfTrack(*first).value_or(track);
                selectTrackSpan(selectionTrackAnchor, track);

                editorState.setTimeSelection(
                    model::BeatRange{juce::jmin(selectionAnchor, beat), juce::jmax(selectionAnchor, beat)});
                dragStarted = true;
                return;
            }

            selectionAnchor = beat;
            selectionTrackAnchor = hit.track;
            editorState.setTimeSelection(std::nullopt);
            setPositionFromClick(beat);
            selectTrackSpan(hit.track, hit.track);

            if (hit.clip != nullptr)
                editorState.selectClip(hit.clip->id); // focus the clicked clip (detail view)
            else
                editorState.clearClipSelection();
            return;
        }
    }
}

void ClipLane::autoScroll(const juce::MouseEvent& e)
{
    const auto x = e.position.x;
    const auto w = static_cast<float>(getWidth());
    float overshoot = 0.0f;
    if (x < 0.0f)
        overshoot = x;
    else if (x > w)
        overshoot = x - w;

    if (std::abs(overshoot) > 0.0f)
    {
        const auto px = juce::jlimit(-40.0f, 40.0f, overshoot);
        zoom.setScrollBeats(zoom.getScrollBeats() + px / zoom.getPixelsPerBeat());
    }

    // Vertically, when tracks overflow the view.
    const auto y = e.position.y;
    const auto h = static_cast<float>(getHeight());
    if (onAutoScrollY && (y < 0.0f || y > h))
        onAutoScrollY(juce::roundToInt(juce::jlimit(-30.0f, 30.0f, y < 0.0f ? y : y - h)));
}

void ClipLane::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == Drag::none)
        return;

    if (!dragStarted)
    {
        if (e.getDistanceFromDragStart() < dragThresholdPx)
            return;
        dragStarted = true;
    }

    autoScroll(e);

    const auto rawDelta = zoom.xToBeat(e.position.x) - beatAtDown;
    const auto spb = edit.secondsPerBeat();

    switch (drag)
    {
        case Drag::move:
        {
            // Alt (Option) copies instead of moving, as in Ableton; it can be pressed mid-drag.
            if (e.mods.isAltDown() != copyDrag)
            {
                copyDrag = e.mods.isAltDown();
                repaint();
            }

            // Snap the grabbed clip's start to the grid; the others follow with the same offset.
            const auto newStart = snapUnlessCmd(dragClipStartAtDown + rawDelta, e.mods);
            auto delta = newStart - dragClipStartAtDown;

            double earliest = dragClipStartAtDown;
            for (const auto& id : movingIds)
                if (const auto* c = edit.findClip(id))
                    earliest = juce::jmin(earliest, c->timelineStartBeats);
            delta = juce::jmax(delta, -earliest);

            // Vertically: follow the pointer's track, keeping every clip on an existing track.
            const auto [lo, hi] = movingTrackRange();
            const auto target = layout.nearestTrack(toContentY(e.position.y));
            const auto trackDelta =
                target < 0 ? 0 : juce::jlimit(-lo, layout.size() - 1 - hi, target - dragTrackAtDown);

            if (!juce::approximatelyEqual(delta, moveDelta) || trackDelta != moveTrackDelta)
            {
                moveDelta = delta;
                moveTrackDelta = trackDelta;
                repaint();
            }
            break;
        }

        case Drag::trimStart:
        {
            const auto* c = edit.findClip(dragClipId);
            if (c == nullptr)
                break;
            // Same limits as Edit::trimClipStart, so the preview matches the result.
            const auto earliest = juce::jmax(0.0, c->timelineStartBeats - c->sourceStartSeconds / spb);
            const auto latest = edit.getClipEndBeats(*c) - minClipBeats;
            const auto start = juce::jlimit(earliest, latest, snapUnlessCmd(c->timelineStartBeats + rawDelta, e.mods));

            trimPreview = *c;
            trimPreview.sourceStartSeconds =
                juce::jmax(0.0, c->sourceStartSeconds + (start - c->timelineStartBeats) * spb);
            trimPreview.timelineStartBeats = start;
            repaint();
            break;
        }

        case Drag::trimEnd:
        {
            const auto* c = edit.findClip(dragClipId);
            if (c == nullptr)
                break;
            const auto earliest = c->timelineStartBeats + minClipBeats;
            const auto latest = c->timelineStartBeats + (clipSourceLength(*c) - c->sourceStartSeconds) / spb;
            const auto end = juce::jlimit(earliest, juce::jmax(earliest, latest),
                                          snapUnlessCmd(edit.getClipEndBeats(*c) + rawDelta, e.mods));

            trimPreview = *c;
            trimPreview.sourceEndSeconds = c->sourceStartSeconds + (end - c->timelineStartBeats) * spb;
            repaint();
            break;
        }

        case Drag::timeSelect:
        {
            const auto beat = juce::jmax(0.0, snapUnlessCmd(zoom.xToBeat(e.position.x), e.mods));
            const model::BeatRange range{juce::jmin(selectionAnchor, beat), juce::jmax(selectionAnchor, beat)};
            editorState.setTimeSelection(range);

            // The drag may span tracks: those become the selected tracks.
            const auto track = layout.nearestTrack(toContentY(e.position.y));
            if (selectionTrackAnchor < 0)
                selectionTrackAnchor = track;
            selectTrackSpan(selectionTrackAnchor, track);

            // Select the clips the time selection touches on those tracks, as Ableton does.
            if (!range.isEmpty())
            {
                juce::Array<juce::Uuid> ids;
                for (const auto& t : edit.getTracks())
                    if (editorState.isTrackSelected(t.id))
                        for (const auto& c : t.clips)
                            if (c.timelineStartBeats < range.end && edit.getClipEndBeats(c) > range.start)
                                ids.add(c.id);
                if (ids != editorState.getSelectedClips())
                    editorState.setSelectedClips(ids);
            }
            repaint();
            break;
        }

        case Drag::none: break;
    }
}

void ClipLane::mouseUp(const juce::MouseEvent&)
{
    const auto finished = drag;
    const auto started = dragStarted;
    drag = Drag::none;
    dragStarted = false;

    if (!started)
    {
        if (finished == Drag::move || finished == Drag::trimStart || finished == Drag::trimEnd)
            repaint();
        return;
    }

    switch (finished)
    {
        case Drag::move:
        {
            const auto& tracks = edit.getTracks();
            const auto targetTrack = dragTrackAtDown + moveTrackDelta;
            if (copyDrag)
            {
                edit.beginGesture("Copy Clips");
                const auto copies = edit.copyClips(movingIds, moveDelta, moveTrackDelta);
                edit.endGesture();
                editorState.setSelectedClips(copies); // like Ableton, the copies end up selected
            }
            else if (!juce::approximatelyEqual(moveDelta, 0.0) || moveTrackDelta != 0)
            {
                edit.beginGesture("Move Clips");
                edit.moveClips(movingIds, moveDelta, moveTrackDelta);
                edit.endGesture();
            }
            if (targetTrack >= 0 && targetTrack < static_cast<int>(tracks.size()))
                editorState.selectTrack(tracks[static_cast<size_t>(targetTrack)].id);
            copyDrag = false;
            moveTrackDelta = 0;
            break;
        }

        case Drag::trimStart:
            edit.beginGesture("Trim Clip");
            edit.trimClipStart(dragClipId, trimPreview.timelineStartBeats);
            edit.endGesture();
            break;

        case Drag::trimEnd:
            edit.beginGesture("Trim Clip");
            edit.trimClipEnd(dragClipId, edit.getClipEndBeats(trimPreview));
            edit.endGesture();
            break;

        case Drag::timeSelect:
            // The insert marker follows the start of the selection.
            if (const auto& sel = editorState.getTimeSelection())
                setPositionFromClick(sel->start);
            break;

        case Drag::none: break;
    }

    repaint();
}

void ClipLane::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    if (const auto hit = hitTestClips(e.position); hit.clip != nullptr)
        editorState.selectClip(hit.clip->id);
}

// =============================================================================================
// Context menu
// =============================================================================================

void ClipLane::showClipMenu(const model::Clip& clip, double beat)
{
    const auto id = clip.id;
    const bool canSplit =
        beat > clip.timelineStartBeats + minClipBeats && beat < edit.getClipEndBeats(clip) - minClipBeats;

    juce::PopupMenu colours;
    for (int i = 0; i < 8; ++i)
    {
        const auto col = model::clipColourForIndex(i);
        colours.addColouredItem(menuColourBase + i, "Colour " + juce::String(i + 1), col, true, col == clip.colour);
    }

    juce::PopupMenu m;
    m.addItem(menuSplit, "Split", canSplit);
    m.addItem(menuDelete, "Delete");
    m.addSeparator();
    m.addItem(menuRename, "Rename...");
    m.addSubMenu("Colour", colours);
    m.addItem(menuResetGain, "Reset Gain", std::abs(clip.gainDb) > 0.0f);

    juce::Component::SafePointer<ClipLane> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [safe, id, beat](int result)
                    {
                        if (safe == nullptr || result == 0)
                            return;
                        auto& self = *safe;

                        if (result >= menuColourBase)
                        {
                            const auto col = model::clipColourForIndex(result - menuColourBase);
                            // Recolour the whole selection if the clip is part of it.
                            if (self.editorState.isSelected(id) && self.editorState.getSelectedClips().size() > 1)
                            {
                                self.edit.beginGesture("Clip Colour");
                                for (const auto& sel : self.editorState.getSelectedClips())
                                    self.edit.setClipColour(sel, col);
                                self.edit.endGesture();
                            }
                            else
                            {
                                self.edit.setClipColour(id, col);
                            }
                            return;
                        }

                        switch (result)
                        {
                            case menuSplit:
                            {
                                // Only this clip's track; focus the right half.
                                if (const auto* track = self.edit.findTrackOfClip(id))
                                    for (const auto& right : self.edit.splitAt(beat, {track->id}))
                                        self.editorState.selectClip(right);
                                break;
                            }

                            case menuDelete:
                            {
                                juce::Array<juce::Uuid> ids;
                                if (self.editorState.isSelected(id))
                                    ids = self.editorState.getSelectedClips();
                                else
                                    ids.add(id);
                                self.editorState.clearClipSelection();
                                self.edit.deleteClips(ids);
                                break;
                            }

                            case menuRename: self.showRenameDialog(id); break;
                            case menuResetGain: self.edit.setClipGain(id, 0.0f); break;
                            default: break;
                        }
                    });
}

void ClipLane::showRenameDialog(const juce::Uuid& id)
{
    const auto* clip = edit.findClip(id);
    if (clip == nullptr)
        return;

    renameWindow =
        std::make_unique<juce::AlertWindow>("Rename Clip", juce::String(), juce::MessageBoxIconType::NoIcon, this);
    renameWindow->addTextEditor("name", clip->name);
    renameWindow->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    renameWindow->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<ClipLane> safe(this);
    renameWindow->enterModalState(true, juce::ModalCallbackFunction::create(
                                            [safe, id](int result)
                                            {
                                                if (safe == nullptr || safe->renameWindow == nullptr)
                                                    return;
                                                const auto name =
                                                    safe->renameWindow->getTextEditorContents("name").trim();
                                                if (result == 1 && name.isNotEmpty())
                                                    safe->edit.setClipName(id, name);
                                                safe->renameWindow.reset();
                                            }));
}

} // namespace gedit::ui
