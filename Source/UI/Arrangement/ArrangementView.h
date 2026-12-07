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

#pragma once

#include "BarRuler.h"
#include "ClipLane.h"
#include "TimelineZoom.h"
#include "TimeRuler.h"
#include "TrackHeader.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

class SourceThumbnail;

/** Ableton-style arrangement: bar ruler + loop brace on top, the audio track lane with its
    header on the right, a min:sec ruler and a horizontal scrollbar at the bottom.

    Accepts browser drags (description "file:<absolute path>") and OS file drops of audio files
    and reports them through onFileDropped. Wheel / trackpad scrolls horizontally; Cmd+wheel or
    pinch zooms around the mouse. Keyboard shortcuts are left to the main window. */
class ArrangementView : public juce::Component,
                        public juce::DragAndDropTarget,
                        public juce::FileDragAndDropTarget,
                        private model::Edit::Listener,
                        private juce::ChangeListener,
                        private juce::ScrollBar::Listener,
                        private juce::Timer
{
public:
    ArrangementView(model::Edit&, model::EditorState&, engine::AudioEngine&, SourceThumbnail&);
    ~ArrangementView() override;

    /** Zoom by a factor of two around the time selection, the playhead (while playing) or the
        insert marker, whichever applies; falls back to the view centre if that is off-screen. */
    void zoomIn();
    void zoomOut();
    /** Fit the whole arrangement (or a few bars if empty) into view. */
    void zoomToFit();
    /** Scroll so `beat` sits near the left edge of the view (zoom unchanged). */
    void scrollToBeat(double beat);

    /** Track height in px; 0 = fill the available height (the default). Clamped to what fits. */
    void setTrackHeight(int heightOrZeroToFill);
    int getTrackHeight() const noexcept { return lane.getTrackHeight(); }

    /** External file drop or browser drag of an audio file. */
    std::function<void(const juce::File&)> onFileDropped;

    // juce::Component
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;

    // juce::DragAndDropTarget (browser)
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    // juce::FileDragAndDropTarget (OS)
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    static constexpr int minLaneHeight = 120;
    static constexpr int minTrackHeight = 40;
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

    bool isAudioFile(const juce::File&) const;
    static std::optional<juce::File> fileFromDescription(const juce::var& description);

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;
    SourceThumbnail& thumbnail;

    TimelineZoom zoom;
    BarRuler barRuler;
    ClipLane lane;
    TimeRuler timeRuler;
    TrackHeader trackHeader;
    juce::ScrollBar scrollBar{false};

    /** Drag handle on the track's bottom edge (Ableton: drag to resize, double-click to reset). */
    class TrackResizer;
    std::unique_ptr<TrackResizer> trackResizer;
    int userTrackHeight = 0; ///< 0 = fill

    juce::File lastSource;
    bool needsFit = true; ///< zoom to fit once the view has a size / a new source arrives
    bool updatingScrollBar = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArrangementView)
};

} // namespace gedit::ui
