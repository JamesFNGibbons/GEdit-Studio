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

#pragma once

#include "TimelineStrip.h"
#include "TrackLayout.h"

#include <optional>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

class SourceThumbnails;
struct StemMenuActions;
class RestoreRegions;

/** The stacked audio track lanes: per track the grid and its clips (painted directly, no child
    components, each with its own source's waveform), the time selection, insert marker /
    playhead, the empty drop area under the last track and the drop indicator.

    The owner (ArrangementView) gives it the vertical layout and scroll offset (setLayout).

    Mouse (snapped to the EditorState grid; hold Cmd to bypass the grid):
      - title strip: click selects (Shift/Cmd toggles in the selection), drag moves the selected
        clips in time and between tracks; Alt-drag copies;
      - fade handles (small squares at the top corners of a clip's waveform, shown on hover and
        selection): drag to set the fade-in / fade-out length; where clips touch, the fades at
        the boundary make a crossfade (both curves are drawn across it);
      - within ~5 px of a clip edge (body): trim that edge;
      - body / empty lane: click sets the insert marker (and the playhead when stopped) and selects
        the track, drag makes a time selection (it may span tracks; time edits still apply to every
        track), Shift-click extends it. Clicking a clip body focuses that clip; clicking empty lane
        clears the clip selection;
      - double-click a clip: select it;
      - right-click a clip: Split / Delete / Rename / Colour / Fade curves / Remove Fades / Reset
        Gain menu; right-click empty lane: the track menu; right-click below the last track:
        onDropAreaMenu.

    Moves and trims are previewed while dragging and committed on mouse-up as one undo step,
    because Edit overwrites whatever a clip lands on: committing every mouse move would chew
    through the neighbours the clip passes over. Moves use EditorState::getPlaceMode (overwrite
    or crossfade drops). Fade drags change only their clip, so they are applied live inside one
    gesture. The tooltip (and so the status bar help) describes whatever is under the pointer.
    Message thread. */
class ClipLane : public TimelineStrip, public juce::TooltipClient
{
public:
    ClipLane(model::Edit&, model::EditorState&, TimelineZoom&, engine::AudioEngine&, SourceThumbnails&);
    ~ClipLane() override;

    /** Where the tracks are (content coordinates) and how far the view is scrolled down. */
    void setLayout(const TrackLayout& layout, int scrollY);
    const TrackLayout& getLayout() const noexcept { return layout; }
    int getScrollY() const noexcept { return scrollY; }

    /** Content y (track layout coordinates) of a y in this component. */
    int toContentY(float y) const noexcept { return static_cast<int>(std::floor(y)) + scrollY; }

    /** Show where a dragged file would land: a line at content y where a new track would go, or a
        highlight over the empty track (index) it would fill, and a marker at `beat`; or hide it
        (contentY nullopt). */
    void setDropIndicator(std::optional<int> contentY, std::optional<double> beat = std::nullopt,
                          std::optional<int> intoTrack = std::nullopt);

    /** Asked to scroll vertically by this many pixels while a drag runs off the top or bottom. */
    std::function<void(int)> onAutoScrollY;
    /** Right-click in the empty area below the last track. */
    std::function<void()> onDropAreaMenu;
    /** "Rename" was picked in the track menu. */
    std::function<void(const juce::Uuid&)> onRenameTrack;
    /** Offer "Separate Stems" in the track and clip menus (nullptr: don't). Not owned; must outlive the lane. */
    void setStemMenuActions(const StemMenuActions* actions) noexcept { stemActions = actions; }
    /** Mark the problem regions the restoration analysis found on clips playing an analysed file
        (nullptr: none). Clicking a marker moves the playhead there. Not owned; must outlive the lane;
        repaint the lane when it changes. */
    void setRestoreRegions(const RestoreRegions* regions) noexcept
    {
        restoreRegions = regions;
        repaint();
    }

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

    /** Help for whatever is under the pointer (shown as a tooltip and in the status bar). */
    juce::String getTooltip() override;

private:
    enum class Zone
    {
        empty,
        title,
        body,
        trimStart,
        trimEnd,
        fadeIn,
        fadeOut
    };
    struct Hit
    {
        Zone zone = Zone::empty;
        const model::Clip* clip = nullptr;
        int track = -1; ///< track under the pointer, -1 in the drop area
    };
    enum class Drag
    {
        none,
        move,
        trimStart,
        trimEnd,
        fadeIn,
        fadeOut,
        timeSelect
    };

    juce::Rectangle<int> getTrackBounds(int trackIndex) const;
    Hit hitTestClips(juce::Point<float>) const;
    void paintGrid(juce::Graphics&, juce::Rectangle<int> area) const;
    /** `previous` / `next`: the clip's neighbours on its track (for crossfades), or null. */
    void paintClip(juce::Graphics&, const model::Clip&, double displayStartBeats, bool selected,
                   juce::Rectangle<int> trackArea, const model::Clip* previous = nullptr,
                   const model::Clip* next = nullptr) const;
    /** Shades the faded part of the waveform and draws the fade (or crossfade) curves and, if
        `handles`, the fade handles. `clipArea` is the whole clip rectangle. */
    void paintFades(juce::Graphics&, const model::Clip&, double displayStartBeats, juce::Rectangle<float> clipArea,
                    const model::Clip* previous, const model::Clip* next, bool handles) const;
    /** Centre of a clip's fade handle, in this component, for a clip drawn at `displayStartBeats`
        on a track whose lane starts at `trackTop` (component y). */
    juce::Point<float> fadeHandleCentre(const model::Clip&, model::FadeEdge, double displayStartBeats,
                                        float trackTop) const;
    void paintGhost(juce::Graphics&, const model::Clip&, juce::Rectangle<int> trackArea) const;
    void paintTimeSelection(juce::Graphics&) const;
    double clipSourceLength(const model::Clip&) const;
    /** The timeline beat where the problem-region marker under `p` starts (a click near the bottom of
        a clip's waveform, over a region), or nullopt. */
    std::optional<double> problemMarkerAt(juce::Point<float> p) const;

    void showClipMenu(const model::Clip&, double beat);
    void showRenameDialog(const juce::Uuid& id);
    void autoScroll(const juce::MouseEvent&);
    void setPositionFromClick(double beat);
    /** Select the tracks from index a to index b (either order). */
    void selectTrackSpan(int a, int b);
    /** Track indices the selected clips are on: {lowest, highest}. */
    std::pair<int, int> movingTrackRange() const;

    engine::AudioEngine& engine;
    SourceThumbnails& thumbnails;

    TrackLayout layout;
    int scrollY = 0;
    std::optional<int> dropLineY;
    std::optional<double> dropBeat;
    std::optional<int> dropIntoTrack;

    // --- drag state -------------------------------------------------------------------------------
    Drag drag = Drag::none;
    bool dragStarted = false; ///< past the small threshold that separates click from drag
    double beatAtDown = 0.0;
    juce::Uuid dragClipId; ///< clip grabbed for move/trim
    double dragClipStartAtDown = 0.0;
    int dragTrackAtDown = 0;           ///< track of the grabbed clip
    juce::Array<juce::Uuid> movingIds; ///< clips being moved
    double moveDelta = 0.0;            ///< previewed move offset, beats
    int moveTrackDelta = 0;            ///< previewed move offset, tracks
    bool copyDrag = false;             ///< Alt held: the drop copies instead of moving
    model::Clip trimPreview;           ///< previewed trimmed clip
    double selectionAnchor = 0.0;      ///< fixed end of the time selection being dragged
    int selectionTrackAnchor = -1;     ///< track the time selection drag started on
    bool fadeGestureOpen = false;      ///< a fade drag has begun its undo gesture
    juce::Uuid hoverClipId;            ///< clip under the pointer: its fade handles are shown

    std::unique_ptr<juce::AlertWindow> renameWindow;
    const StemMenuActions* stemActions = nullptr;
    const RestoreRegions* restoreRegions = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipLane)
};

} // namespace gedit::ui
