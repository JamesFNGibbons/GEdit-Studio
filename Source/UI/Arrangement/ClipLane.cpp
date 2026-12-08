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

#include "ClipLane.h"

#include "DSP/Primitives/Fade.h"
#include "Engine/AudioEngine.h"
#include "UI/Mixer/TrackMixControls.h"
#include "UI/Restore/RestoreRegions.h"
#include "UI/SourceThumbnails.h"

namespace gedit::ui
{

namespace
{
constexpr float edgeGrabPx = 5.0f; // trim handle reach either side of a clip edge
constexpr int dragThresholdPx = 3; // movement before a click becomes a drag
constexpr double minClipBeats = model::ClipTiming::minLengthBeats;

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
    menuFadeInLinear,
    menuFadeInEqualPower,
    menuFadeOutLinear,
    menuFadeOutEqualPower,
    menuRemoveFades,
    menuStemsFirst = 50,   // to menuStemsFirst + 10 (addStemMenuItems)
    menuRestoreFirst = 70, // to menuRestoreFirst + 2 (addRestoreMenuItems)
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
        const auto& clips = tracks[static_cast<size_t>(i)].clips;
        for (size_t k = 0; k < clips.size(); ++k)
        {
            const auto& c = clips[k];
            if (moving && movingIds.contains(c.id) && !copyDrag)
            {
                paintGhost(g, c, area);
                continue;
            }
            if (trimming && c.id == dragClipId)
                continue;
            paintClip(g, c, c.timelineStartBeats, selection.contains(c.id), area, k > 0 ? &clips[k - 1] : nullptr,
                      k + 1 < clips.size() ? &clips[k + 1] : nullptr);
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
                         juce::Rectangle<int> trackArea, const model::Clip* previous, const model::Clip* next) const
{
    // The clip as shown: at displayStart, which differs from its own start while it is being dragged.
    auto shown = c;
    shown.timelineStartBeats = displayStart;
    const auto timing = edit.getClipTiming();
    const auto displayEnd = timing.endBeats(shown);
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
            const auto s1 = timing.beatToSourceSeconds(shown, zoom.xToBeat(ix1));
            const auto s2 = timing.beatToSourceSeconds(shown, zoom.xToBeat(ix2));
            const auto gain =
                juce::jlimit(0.05f, 64.0f, juce::Decibels::decibelsToGain(c.gainDb) * editorState.getWaveformZoom());

            g.setColour(waveColour);
            const auto bodyY = static_cast<int>(body.getY());
            const auto bodyHeight = static_cast<int>(body.getHeight());
            if (!model::ClipTiming::isWarped(c) || c.warpMarkers.empty())
            {
                thumbnails.drawRange(g, source->file, juce::Rectangle<int>(ix1, bodyY, ix2 - ix1, bodyHeight), s1, s2,
                                     gain);
            }
            else
            {
                // Warp markers (issue #34): each stretch between them plays at its own rate, so it is
                // drawn into its own columns.
                timing.forEachSegment(
                    shown,
                    [&](const model::ClipTiming::Segment& segment)
                    {
                        const auto xa = juce::jmax(ix1, juce::roundToInt(zoom.beatToX(timing.sourceSecondsToBeat(
                                                            shown, segment.sourceStartSeconds))));
                        const auto xb = juce::jmin(ix2, juce::roundToInt(zoom.beatToX(timing.sourceSecondsToBeat(
                                                            shown, segment.sourceEndSeconds))));
                        if (xb <= xa)
                            return;
                        thumbnails.drawRange(g, source->file, juce::Rectangle<int>(xa, bodyY, xb - xa, bodyHeight),
                                             timing.beatToSourceSeconds(shown, zoom.xToBeat(xa)),
                                             timing.beatToSourceSeconds(shown, zoom.xToBeat(xb)), gain);
                    });

                // And a tiny tick on the waveform's top edge at each marker.
                g.setColour(theme::warpClipTick);
                for (const auto& m : c.warpMarkers)
                {
                    if (m.sourceSeconds < c.sourceStartSeconds || m.sourceSeconds > c.sourceEndSeconds)
                        continue;
                    const auto x = static_cast<float>(zoom.beatToX(timing.sourceSecondsToBeat(shown, m.sourceSeconds)));
                    if (x >= static_cast<float>(wx1) && x <= static_cast<float>(wx2))
                        g.fillRect(
                            juce::Rectangle<float>(std::round(x) - 0.5f, body.getY(), 1.0f, theme::warpClipTickHeight));
                }
            }

            // Problems the restoration analysis found in this file: a faint band over the waveform and
            // a tick along its bottom (click it to move the playhead there).
            if (restoreRegions != nullptr)
                if (const auto* regions = restoreRegions->find(source->file))
                {
                    const auto markerHeight = static_cast<float>(theme::restoreMarkerHeight);
                    for (const auto& [from, to] : *regions)
                    {
                        if (static_cast<double>(to) <= c.sourceStartSeconds ||
                            static_cast<double>(from) >= c.sourceEndSeconds)
                            continue;
                        const auto bx1 =
                            juce::jmax(body.getX(), static_cast<float>(zoom.beatToX(
                                                        timing.sourceSecondsToBeat(shown, static_cast<double>(from)))));
                        const auto bx2 = juce::jmin(body.getRight(),
                                                    static_cast<float>(zoom.beatToX(
                                                        timing.sourceSecondsToBeat(shown, static_cast<double>(to)))));
                        const auto width = juce::jmax(2.0f, bx2 - bx1);
                        g.setColour(theme::restoreMarkerFill);
                        g.fillRect(juce::Rectangle<float>(bx1, body.getY(), width, body.getHeight()));
                        g.setColour(theme::restoreMarker);
                        g.fillRect(juce::Rectangle<float>(bx1, body.getBottom() - markerHeight, width, markerHeight));
                    }
                }
        }
    }

    paintFades(g, c, displayStart, r, previous, next, selected || c.id == hoverClipId);

    // Title text sticks to the left edge of the view when the clip starts off-screen.
    const auto textLeft = juce::jmax(title.getX(), 0.0f) + 4.0f;
    auto textArea = title.withLeft(textLeft).withRight(title.getRight() - 3.0f);
    if (textArea.getWidth() > 10.0f)
    {
        // "R": the clip plays a restored version of its file.
        if (const auto* clipSource = edit.findSourceOfClip(c);
            clipSource != nullptr && clipSource->isRestored() && textArea.getWidth() > 40.0f)
        {
            const auto size = static_cast<float>(theme::restoreRestoredBadgeSize);
            const auto badge = textArea.removeFromRight(size).withSizeKeepingCentre(size, size);
            textArea.removeFromRight(3.0f);
            g.setColour(theme::restoreRestoredBadge);
            g.fillRoundedRectangle(badge, theme::cornerRadius);
            g.setColour(theme::textOnAccent);
            g.setFont(theme::font(theme::restoreSmallHeight - 1.0f, true));
            g.drawText("R", badge, juce::Justification::centred, false);
        }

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

juce::Point<float> ClipLane::fadeHandleCentre(const model::Clip& c, model::FadeEdge edge, double displayStart,
                                              float trackTop) const
{
    const auto start = zoom.beatToXf(displayStart);
    const auto end = zoom.beatToXf(displayStart + edit.getClipLengthBeats(c));
    const auto x = edge == model::FadeEdge::in
                       ? zoom.beatToXf(displayStart + edit.getFadeBeats(c, edge))
                       : zoom.beatToXf(displayStart + edit.getClipLengthBeats(c) - edit.getFadeBeats(c, edge));
    // Keep a zero-length fade's handle just inside the clip's corner so it can be grabbed.
    const auto half = theme::fadeHandleSize * 0.5f;
    const auto lo = start + half, hi = juce::jmax(lo, end - half - 1.0f);
    return {juce::jlimit(lo, hi, x), trackTop + 1.0f + static_cast<float>(theme::clipTitleHeight) + half + 1.0f};
}

void ClipLane::paintFades(juce::Graphics& g, const model::Clip& c, double displayStart, juce::Rectangle<float> clipArea,
                          const model::Clip* previous, const model::Clip* next, bool handles) const
{
    const auto body = clipArea.withTrimmedTop(static_cast<float>(theme::clipTitleHeight));
    if (body.getHeight() < 4.0f || body.getWidth() < 2.0f)
        return;

    const auto shapeOf = [](model::FadeCurve curve)
    { return curve == model::FadeCurve::equalPower ? dsp::FadeShape::equalPower : dsp::FadeShape::linear; };

    /** A fade drawn over [from, to] beats; `crossfade` also draws the neighbour's opposite curve. */
    struct Span
    {
        double from = 0.0, to = 0.0;
        dsp::FadeShape shape = dsp::FadeShape::linear;
        bool crossfade = false;
    };

    // Where clips touch, their fades make one crossfade across the boundary (as the renderer plays
    // it, ignoring the rare case of a source too short to play on under the whole fade).
    const auto start = displayStart;
    const auto end = displayStart + edit.getClipLengthBeats(c);
    const auto touching = [&](const model::Clip* other, double at, bool otherIsBefore)
    {
        if (other == nullptr || !juce::approximatelyEqual(displayStart, c.timelineStartBeats))
            return false;
        const auto edge = otherIsBefore ? edit.getClipEndBeats(*other) : other->timelineStartBeats;
        return std::abs(edge - at) < 1.0e-6;
    };

    Span in{start, start + edit.getFadeBeats(c, model::FadeEdge::in), shapeOf(c.fadeIn.curve)};
    if (touching(previous, start, true) && (previous->fadeOut.isActive() || c.fadeIn.isActive()))
    {
        in.from = start - edit.getFadeBeats(*previous, model::FadeEdge::out);
        in.crossfade = true;
        if (previous->fadeOut.seconds > c.fadeIn.seconds)
            in.shape = shapeOf(previous->fadeOut.curve);
    }

    Span out{end - edit.getFadeBeats(c, model::FadeEdge::out), end, shapeOf(c.fadeOut.curve)};
    if (touching(next, end, false) && (next->fadeIn.isActive() || c.fadeOut.isActive()))
    {
        out.to = end + edit.getFadeBeats(*next, model::FadeEdge::in);
        out.crossfade = true;
        if (next->fadeIn.seconds >= c.fadeOut.seconds)
            out.shape = shapeOf(next->fadeIn.curve);
    }

    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(body.getSmallestIntegerContainer());
        const auto visible = g.getClipBounds();

        const auto drawSpan = [&](const Span& span, bool rising)
        {
            const auto x0 = zoom.beatToXf(span.from);
            const auto x1 = zoom.beatToXf(span.to);
            const auto width = static_cast<double>(x1 - x0);
            if (width < 0.5)
                return;

            const auto gainAt = [&](float x, bool up)
            {
                const auto d = up ? static_cast<double>(x - x0) : static_cast<double>(x1 - x);
                return dsp::fadeGainAt(span.shape, d, width);
            };
            const auto yFor = [&](float gain) { return body.getBottom() - gain * body.getHeight(); };

            const auto from = juce::jmax(x0, static_cast<float>(visible.getX()) - 2.0f);
            const auto to = juce::jmin(x1, static_cast<float>(visible.getRight()) + 2.0f);
            if (to <= from)
                return;

            // Shade what the fade turns down: one column per pixel, from the top down to the curve.
            g.setColour(theme::fadeShade);
            for (auto x = std::floor(from); x < to; x += 1.0f)
                g.fillRect(juce::Rectangle<float>(x, body.getY(), 1.0f, yFor(gainAt(x + 0.5f, rising)) - body.getY()));

            const auto drawCurve = [&](bool up, juce::Colour colour)
            {
                g.setColour(colour);
                auto prevX = from;
                auto prevY = yFor(gainAt(from, up));
                for (auto x = from + 2.0f;; x += 2.0f)
                {
                    const auto cx = juce::jmin(x, to);
                    const auto cy = yFor(gainAt(cx, up));
                    g.drawLine(prevX, prevY, cx, cy, theme::fadeCurveThickness);
                    prevX = cx;
                    prevY = cy;
                    if (cx >= to)
                        break;
                }
            };
            if (span.crossfade)
                drawCurve(!rising, theme::fadeCurve.withMultipliedAlpha(0.45f)); // the neighbour's side
            drawCurve(rising, theme::fadeCurve);
        };

        drawSpan(in, true);
        drawSpan(out, false);
    }

    if (handles)
    {
        for (const auto edge : {model::FadeEdge::in, model::FadeEdge::out})
        {
            const auto centre = fadeHandleCentre(c, edge, displayStart, clipArea.getY() - 1.0f);
            if (!clipArea.contains(centre))
                continue;
            const auto box = juce::Rectangle<float>(theme::fadeHandleSize, theme::fadeHandleSize).withCentre(centre);
            g.setColour(theme::fadeHandle);
            g.fillRect(box);
            g.setColour(theme::fadeHandleOutline);
            g.drawRect(box, 1.0f);
        }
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
    const model::Clip* fadeClip = nullptr;
    auto fadeZone = Zone::empty;
    auto bestFadeDist = theme::fadeHandleGrabPx + 1.0f;
    const auto trackTop = static_cast<float>(getTrackBounds(*trackIndex).getY());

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

        // Fade handles sit at the top corners of the waveform and win over the trim edges there.
        for (const auto edge : {model::FadeEdge::in, model::FadeEdge::out})
        {
            const auto centre = fadeHandleCentre(c, edge, c.timelineStartBeats, trackTop);
            const auto d = juce::jmax(std::abs(p.x - centre.x), std::abs(p.y - centre.y));
            if (d <= theme::fadeHandleGrabPx && d < bestFadeDist)
            {
                bestFadeDist = d;
                fadeClip = &c;
                fadeZone = edge == model::FadeEdge::in ? Zone::fadeIn : Zone::fadeOut;
            }
        }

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

    if (fadeClip != nullptr)
    {
        result.zone = fadeZone;
        result.clip = fadeClip;
    }
    else if (edgeClip != nullptr)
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
    const auto hit = hitTestClips(e.position);
    switch (hit.zone)
    {
        case Zone::trimStart:
        case Zone::trimEnd: setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); break;
        case Zone::fadeIn:
        case Zone::fadeOut: setMouseCursor(juce::MouseCursor::DraggingHandCursor); break;
        case Zone::title:
        case Zone::body:
        case Zone::empty: setMouseCursor(juce::MouseCursor::NormalCursor); break;
    }

    // Show the hovered clip's fade handles.
    const auto hovered = hit.clip != nullptr ? hit.clip->id : juce::Uuid::null();
    if (hovered != hoverClipId)
    {
        hoverClipId = hovered;
        repaint();
    }
}

void ClipLane::mouseExit(const juce::MouseEvent&)
{
    if (!hoverClipId.isNull() && drag == Drag::none)
    {
        hoverClipId = juce::Uuid::null();
        repaint();
    }
}

juce::String ClipLane::getTooltip()
{
    if (drag != Drag::none)
        return {};

    if (problemMarkerAt(getMouseXYRelative().toFloat()))
        return "A problem the restoration analysis found here (clicks, crackle, clipping...): click to move the "
               "playhead to it. Fix it in the Restore view below.";

    switch (hitTestClips(getMouseXYRelative().toFloat()).zone)
    {
        case Zone::fadeIn:
            return "Fade in: drag to set its length (snaps to the grid while quantise is on; hold Cmd to drag "
                   "freely). Where the clip touches the one before, the fades make a crossfade. Right-click for the "
                   "fade curve.";
        case Zone::fadeOut:
            return "Fade out: drag to set its length (snaps to the grid while quantise is on; hold Cmd to drag "
                   "freely). Where the clip touches the one after, the fades make a crossfade. Right-click for the "
                   "fade curve.";
        case Zone::trimStart: return "Drag to trim the start of the clip (hold Cmd to bypass the grid).";
        case Zone::trimEnd: return "Drag to trim the end of the clip (hold Cmd to bypass the grid).";
        case Zone::title:
            return "Clip: click to select, drag to move (Alt-drag copies). With XF on, a clip dropped over another's "
                   "edge crossfades into it. Right-click for clip options.";
        case Zone::body:
            return "Click to set the insert marker, drag to select time. Drag the squares at the top corners to "
                   "fade. Right-click for clip options.";
        case Zone::empty: return "Click to set the insert marker, drag to select time. Drop audio files here.";
    }
    return {};
}

std::optional<double> ClipLane::problemMarkerAt(juce::Point<float> p) const
{
    if (restoreRegions == nullptr)
        return std::nullopt;
    const auto hit = hitTestClips(p);
    if (hit.clip == nullptr || hit.zone != Zone::body)
        return std::nullopt;

    // Near the bottom of the waveform, as paintClip draws it.
    const auto trackArea = getTrackBounds(hit.track).toFloat();
    const auto waveBottom = trackArea.getY() + trackArea.getHeight() - 4.0f;
    if (p.y < waveBottom - static_cast<float>(theme::restoreMarkerHitPx) || p.y > waveBottom + 2.0f)
        return std::nullopt;

    const auto& clip = *hit.clip;
    const auto* source = edit.findSourceOfClip(clip);
    if (source == nullptr)
        return std::nullopt;
    const auto seconds = edit.clipBeatToSourceSeconds(clip, zoom.xToBeat(static_cast<double>(p.x)));
    // A few pixels either side count, so a narrow marker can be hit.
    const auto tolerance =
        std::abs(edit.clipBeatToSourceSeconds(clip, zoom.xToBeat(static_cast<double>(p.x) + 3.0)) - seconds);
    if (const auto region = restoreRegions->regionAt(source->file, seconds, tolerance))
        return edit.sourceSecondsToClipBeat(clip,
                                            juce::jmax(static_cast<double>(region->first), clip.sourceStartSeconds));
    return std::nullopt;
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
            showTrackMenu(
                edit, editorState, trackId, *this,
                [safe, trackId]
                {
                    if (safe != nullptr && safe->onRenameTrack)
                        safe->onRenameTrack(trackId);
                },
                stemActions);
        }
        else if (onDropAreaMenu)
        {
            onDropAreaMenu();
        }
        return;
    }

    // A problem-region marker: the playhead goes to the problem.
    if (const auto marker = problemMarkerAt(e.position))
    {
        editorState.setInsertMarkerBeats(*marker);
        engine.setPositionBeats(*marker);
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

        case Zone::fadeIn:
        case Zone::fadeOut:
        {
            if (!editorState.isSelected(hit.clip->id))
                editorState.selectClip(hit.clip->id);
            editorState.selectTrack(trackIdAt(hit.track));
            drag = hit.zone == Zone::fadeIn ? Drag::fadeIn : Drag::fadeOut;
            dragClipId = hit.clip->id;
            hoverClipId = hit.clip->id;
            fadeGestureOpen = false;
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
    const auto timing = edit.getClipTiming();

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
            // The same trim as Edit::trimClipStart, so the preview matches the result.
            trimPreview = timing.withStartTrimmed(*c, snapUnlessCmd(c->timelineStartBeats + rawDelta, e.mods));
            repaint();
            break;
        }

        case Drag::trimEnd:
        {
            const auto* c = edit.findClip(dragClipId);
            if (c == nullptr)
                break;
            // The same trim as Edit::trimClipEnd, so the preview matches the result.
            trimPreview = timing.withEndTrimmed(*c, snapUnlessCmd(edit.getClipEndBeats(*c) + rawDelta, e.mods),
                                                clipSourceLength(*c));
            repaint();
            break;
        }

        case Drag::fadeIn:
        case Drag::fadeOut:
        {
            const auto* c = edit.findClip(dragClipId);
            if (c == nullptr)
                break;
            // The fade's inner end follows the pointer, snapped to the grid; Edit limits the length
            // to what the clip has room for. It only changes this clip, so it is applied live.
            const auto edge = drag == Drag::fadeIn ? model::FadeEdge::in : model::FadeEdge::out;
            const auto beat = snapUnlessCmd(zoom.xToBeat(e.position.x), e.mods);
            const auto lengthBeats =
                edge == model::FadeEdge::in ? beat - c->timelineStartBeats : edit.getClipEndBeats(*c) - beat;
            if (!fadeGestureOpen)
            {
                edit.beginGesture(edge == model::FadeEdge::in ? "Fade In" : "Fade Out");
                fadeGestureOpen = true;
            }
            edit.setClipFade(dragClipId, edge, timing.beatsToSourceSeconds(*c, juce::jmax(0.0, lengthBeats)));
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

    if (fadeGestureOpen)
    {
        edit.endGesture();
        fadeGestureOpen = false;
    }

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
                const auto copies = edit.copyClips(movingIds, moveDelta, moveTrackDelta, editorState.getPlaceMode());
                edit.endGesture();
                editorState.setSelectedClips(copies); // like Ableton, the copies end up selected
            }
            else if (!juce::approximatelyEqual(moveDelta, 0.0) || moveTrackDelta != 0)
            {
                edit.beginGesture("Move Clips");
                edit.moveClips(movingIds, moveDelta, moveTrackDelta, editorState.getPlaceMode());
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

        case Drag::fadeIn:
        case Drag::fadeOut: break; // already applied while dragging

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
    m.addSeparator();

    const auto curveMenu = [](const model::ClipFade& fade, int linearId, int equalPowerId)
    {
        juce::PopupMenu curves;
        curves.addItem(linearId, "Linear", true, fade.curve == model::FadeCurve::linear);
        curves.addItem(equalPowerId, "Equal Power", true, fade.curve == model::FadeCurve::equalPower);
        return curves;
    };
    m.addSubMenu("Fade In Curve", curveMenu(clip.fadeIn, menuFadeInLinear, menuFadeInEqualPower));
    m.addSubMenu("Fade Out Curve", curveMenu(clip.fadeOut, menuFadeOutLinear, menuFadeOutEqualPower));
    m.addItem(menuRemoveFades, "Remove Fades", clip.fadeIn.isActive() || clip.fadeOut.isActive());

    // Separating stems works on the clip's whole track (the stems line up with all its clips).
    const auto* track = edit.findTrackOfClip(id);
    const auto trackId = track != nullptr ? track->id : juce::Uuid::null();
    if (track != nullptr && stemActions != nullptr)
    {
        m.addSeparator();
        addStemMenuItems(m, *stemActions, *track, menuStemsFirst);
        addRestoreMenuItems(m, *stemActions, *track, menuRestoreFirst);
    }

    juce::Component::SafePointer<ClipLane> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [safe, id, beat, trackId](int result)
                    {
                        if (safe == nullptr || result == 0)
                            return;
                        auto& self = *safe;

                        if (self.stemActions != nullptr && self.edit.findTrack(trackId) != nullptr &&
                            (handleStemMenuResult(*self.stemActions, trackId, result, menuStemsFirst) ||
                             handleRestoreMenuResult(*self.stemActions, trackId, result, menuRestoreFirst)))
                            return;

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
                                if (const auto* clipTrack = self.edit.findTrackOfClip(id))
                                    for (const auto& right : self.edit.splitAt(beat, {clipTrack->id}))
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
                            case menuFadeInLinear:
                                self.edit.setClipFadeCurve(id, model::FadeEdge::in, model::FadeCurve::linear);
                                break;
                            case menuFadeInEqualPower:
                                self.edit.setClipFadeCurve(id, model::FadeEdge::in, model::FadeCurve::equalPower);
                                break;
                            case menuFadeOutLinear:
                                self.edit.setClipFadeCurve(id, model::FadeEdge::out, model::FadeCurve::linear);
                                break;
                            case menuFadeOutEqualPower:
                                self.edit.setClipFadeCurve(id, model::FadeEdge::out, model::FadeCurve::equalPower);
                                break;
                            case menuRemoveFades: self.edit.removeClipFades(id); break;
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
