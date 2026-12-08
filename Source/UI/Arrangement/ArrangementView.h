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

#include "BarRuler.h"
#include "ClipLane.h"
#include "TimelineZoom.h"
#include "TimeRuler.h"
#include "TrackHeader.h"
#include "TrackLayout.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

class SourceThumbnails;

/** Ableton-style arrangement: bar ruler + loop brace on top, the stacked track lanes with their
    headers on the right (scrolling vertically when they don't fit), a min:sec ruler and a
    horizontal scrollbar at the bottom.

    Each track has its own height (drag its bottom edge, Alt+scroll over it; double-click the edge
    to reset). A single track fills the view until it is sized. Track heights are view state, not
    part of the edit.

    Accepts browser drags (description "file:<absolute path>") and OS file drops of audio files and
    reports them through onFilesDropped with where they should go: dropped onto an empty track, it
    goes on that track; dropped onto another track, the new track goes below it; dropped under the
    last track, it goes at the end. A line (or a highlight over the empty track) shows the spot
    while dragging. Right-clicking the empty area below the last track offers Insert Audio Track.
    Wheel / trackpad scrolls (vertically through the tracks when they overflow,
    Shift or a sideways swipe for time); Cmd+wheel or pinch zooms around the mouse. Keyboard
    shortcuts are left to the main window. Message thread. */
class ArrangementView : public juce::Component,
                        public juce::DragAndDropTarget,
                        public juce::FileDragAndDropTarget,
                        private model::Edit::Listener,
                        private juce::ChangeListener,
                        private juce::ScrollBar::Listener,
                        private juce::Timer
{
public:
    ArrangementView(model::Edit&, model::EditorState&, engine::AudioEngine&, SourceThumbnails&);
    ~ArrangementView() override;

    /** Zoom by a factor of two around the time selection, the playhead (while playing) or the
        insert marker, whichever applies; falls back to the view centre if that is off-screen. */
    void zoomIn();
    void zoomOut();
    /** Fit the whole arrangement (or a few bars if empty) into view. */
    void zoomToFit();
    /** Scroll so `beat` sits near the left edge of the view (zoom unchanged). */
    void scrollToBeat(double beat);
    /** The timeline range in view, in beats (e.g. for the overview's view box). Message thread. */
    model::BeatRange getVisibleRange() const noexcept { return {zoom.getScrollBeats(), zoom.getEndBeats()}; }
    /** Called after the view zooms or scrolls horizontally (e.g. so the overview can follow). */
    std::function<void()> onViewChanged;
    /** A track header asked for its track's devices (its "FX" badge, or a device dropped on it); the
        track is selected already. */
    std::function<void()> onShowDevices;
    /** Width of the timeline lanes, i.e. everything left of the track headers, in px. */
    int getLaneWidth() const noexcept { return juce::jmax(1, getWidth() - theme::trackHeaderWidth); }

    /** Set one track's height in px; 0 = the default (a single track fills the view). */
    void setTrackHeight(const juce::Uuid& trackId, int heightOrZeroForDefault);
    /** Fit the tracks into the view: a single track fills it, several share it evenly. */
    void fitTrackHeights();

    /** Offer "Separate Stems" in the track header, track and clip right-click menus (nullptr: don't).
        Not owned; must outlive the view. */
    void setStemMenuActions(const StemMenuActions* actions);
    /** Mark the restoration analysis's problem regions on the clips (nullptr: none); see
        ClipLane::setRestoreRegions. Not owned; must outlive the view. Repaints. */
    void setRestoreRegions(const RestoreRegions* regions) { lane.setRestoreRegions(regions); }

    /** Audio files dropped from the browser or the OS: where the first new track goes (track index),
        the empty track it was dropped onto (which the first file should fill instead) if any, and the
        beat its bar 1 should land on (snapped to a bar while quantise is on). */
    std::function<void(const juce::Array<juce::File>& files, int insertIndex, std::optional<juce::Uuid> intoTrack,
                       double beat)>
        onFilesDropped;

    // juce::Component
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;

    // juce::DragAndDropTarget (browser)
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    // juce::FileDragAndDropTarget (OS)
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int x, int y) override;
    void fileDragMove(const juce::StringArray&, int x, int y) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    static constexpr int minLaneHeight = 120;
    static constexpr int scrollBarHeight = 10;
    /** Smallest size the view lays out sensibly at. */
    static constexpr int minimumHeight = 2 * theme::rulerHeight + minLaneHeight + scrollBarHeight;

private:
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void scrollBarMoved(juce::ScrollBar*, double newRangeStart) override;
    void timerCallback() override;

    void zoomChanged();
    void updateZoomLimits();
    void updateScrollBar();
    void zoomAround(double factor);
    double clampScroll(double beats) const;
    double zoomAnchorBeat() const;
    void repaintTimeline();

    /** Match the headers to the edit's tracks and refresh their values, then lay out. */
    void updateTracks();
    void layoutTracks();
    void setScrollY(int y);
    juce::Rectangle<int> getTracksArea() const;

    /** Where a drop at (x, y) in this component would put a new track (or the empty track it would
        fill), and at which beat. */
    struct DropTarget
    {
        int insertIndex = 0;
        std::optional<int> intoTrack; ///< index of the empty track under the pointer
        double beat = 0.0;
    };
    DropTarget getDropTarget(juce::Point<int>) const;
    void showDropIndicator(juce::Point<int>);
    void hideDropIndicator();
    void dropFiles(const juce::Array<juce::File>&, juce::Point<int>);

    void reorderDrag(const juce::Uuid& trackId, int headerColumnY);
    void reorderEnd(const juce::Uuid& trackId, bool commit);

    /** The menu for the empty area below the last track: Insert Audio Track (at the end). */
    void showDropAreaMenu();

    bool isAudioFile(const juce::File&) const;
    static std::optional<juce::File> fileFromDescription(const juce::var& description);

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;
    SourceThumbnails& thumbnails;

    TimelineZoom zoom;
    BarRuler barRuler;
    ClipLane lane;
    TimeRuler timeRuler;
    juce::ScrollBar scrollBar{false};
    juce::ScrollBar verticalScrollBar{true};

    /** The column of track headers right of the lanes, clipped to the track area. */
    class HeaderColumn;
    std::unique_ptr<HeaderColumn> headerColumn;
    std::vector<std::unique_ptr<TrackHeader>> headers; ///< one per track, in track order
    const StemMenuActions* stemActions = nullptr;      ///< given to the lane and every header

    /** Drag handle on a track's bottom edge (Ableton: drag to resize, double-click to reset). */
    class TrackResizer;
    std::vector<std::unique_ptr<TrackResizer>> resizers;

    std::map<juce::Uuid, int> userHeights; ///< heights the user gave tracks; absent = default
    TrackLayout layout;
    int scrollY = 0;
    std::optional<int> reorderIndex;
    int meterTick = 0;

    juce::Uuid lastPrimarySource;
    bool needsFit = true; ///< zoom to fit once the view has a size / a new source arrives
    bool updatingScrollBar = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArrangementView)
};

} // namespace gedit::ui
