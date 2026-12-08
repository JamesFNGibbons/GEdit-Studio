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

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstddef>
#include <optional>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

class SourceThumbnails;
class RestoreRegions;

/** The Clip View's sample editor: the focused clip's whole source waveform, zoomable and scrollable, with

    - the source's own beat grid (bars numbered along a thin ruler),
    - the focused clip's source region highlighted, with draggable start/end handles
      (snapping to the grid while quantise is on, unless Cmd is held),
    - a draggable first-downbeat marker ("1.1.1") that moves the source's grid (the project grid
      for the first source),
    - the playhead, mapped into source time, while the focused clip is the one playing,
    - for a warped clip (issue #34): the waveform drawn through its warp map (WarpMarkerLayout), so
      warped stretches visibly stretch and squeeze against a steady grid; its warp markers as small
      yellow handles on the waveform's top edge; and the detected transients and beats, faintly, as
      guides for placing them.

    Every drag is folded into a single undo step via Edit::beginGesture/endGesture.
    Mouse: wheel scrolls, Cmd+wheel or pinch zooms around the pointer, dragging empty space
    scrolls, Shift+double-click (or Shift+Z) zooms to fit. On a warped clip, double-click adds a
    warp marker (onto a transient if one is near), dragging a marker moves its beat (the audio
    stretches either side; it snaps to the grid while quantise is on, unless Cmd is held), Alt-drag
    slides the audio under it, and right-click offers Delete on a marker, or Auto-Warp and Clear
    elsewhere. On an unwarped clip double-click still zooms to fit. */
class SampleEditor : public juce::Component, private juce::Timer, public juce::TooltipClient
{
public:
    SampleEditor(model::Edit&, model::EditorState&, engine::AudioEngine&, SourceThumbnails&);
    ~SampleEditor() override;

    /** Show this clip's region (nullopt: none). Call whenever the edit or selection changes. */
    void setClip(std::optional<juce::Uuid> clipId);
    /** Re-read the edit (source length may have changed) and repaint. */
    void refresh();

    void zoomToFit();

    /** Mark the restoration analysis's problem regions on the waveform (nullptr: none); clicking
        one moves the playhead there (on the clip). Not owned; must outlive the editor. */
    void setRestoreRegions(const RestoreRegions* regions)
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
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;
    void mouseExit(const juce::MouseEvent&) override;
    /** Shift+Z zooms to fit. */
    bool keyPressed(const juce::KeyPress&) override;
    /** What the pointer is over: a warp marker, the first-beat marker, or the editor in general. */
    juce::String getTooltip() override;

private:
    enum class Target
    {
        none,
        clipStart,
        clipEnd,
        firstBeat,
        warpMarker,
        scroll
    };

    static constexpr int rulerHeight = 16;
    static constexpr int scrollIndicatorHeight = 3;
    static constexpr int handleHitPixels = 5;

    void timerCallback() override;

    const model::Clip* getClip() const;
    /** The focused clip's source, or nullptr. */
    const model::Source* getSource() const;
    juce::File getSourceFile() const;
    double getSourceLength() const;
    /** The source's own tempo and bar 1 (the project grid for the first source). */
    model::BeatGrid getSourceGrid() const;

    juce::Rectangle<int> getRulerArea() const { return getLocalBounds().removeFromTop(rulerHeight); }
    juce::Rectangle<int> getWaveArea() const { return getLocalBounds().withTrimmedTop(rulerHeight); }

    // The horizontal axis is in display seconds (see WarpMarkerLayout): source seconds for an
    // unwarped clip, the clip's warped beat line for a warped one. viewStart/viewEnd are display
    // seconds; secondsToX and xToSeconds take and give source seconds.
    double toDisplay(double sourceSeconds) const;
    double fromDisplay(double display) const;
    float displayToX(double display) const;
    double xToDisplay(float x) const;
    float secondsToX(double seconds) const;
    double xToSeconds(float x) const;
    void setViewRange(double start, double end);
    void zoomAround(double anchorDisplay, double factor);

    Target hitTestTarget(juce::Point<float>) const;
    /** The warp marker whose handle is under `p`, if the clip is warped. */
    std::optional<std::size_t> warpMarkerAt(juce::Point<float> p) const;
    void updateCursor(Target);
    /** Right-click: Delete on a marker; Auto-Warp and Clear Warp Markers elsewhere. */
    void showWarpMenu(std::optional<std::size_t> marker);
    /** Draw the source's waveform from viewStart to viewEnd into `area`, through the warp map. */
    void drawWaveform(juce::Graphics&, juce::Rectangle<int> area) const;

    /** Source-time position of the playhead if the focused clip is playing, else nullopt. */
    std::optional<double> computePlayheadSeconds() const;

    void paintGrid(juce::Graphics&) const;
    void paintRegion(juce::Graphics&, const model::Clip&) const;
    void paintFirstBeatMarker(juce::Graphics&) const;
    /** The detected transients and beats, faintly (warped clips only). */
    void paintWarpGuides(juce::Graphics&, const model::Clip&) const;
    void paintWarpMarkers(juce::Graphics&, const model::Clip&) const;
    void paintScrollIndicator(juce::Graphics&) const;

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;
    SourceThumbnails& thumbnails;

    std::optional<juce::Uuid> clipId;
    juce::File shownSource;
    double shownSourceLength = 0.0;

    double viewStart = 0.0, viewEnd = 1.0; // visible source range, seconds

    // Drag state.
    Target dragTarget = Target::none;
    bool inGesture = false;
    double dragStartSeconds = 0.0; // pointer position in source time at mouse-down
    double dragStartValue = 0.0;   // the dragged value at mouse-down
    double dragOtherEdge = 0.0;    // the clip edge not being dragged
    double dragViewStart = 0.0, dragViewEnd = 0.0;
    double dragStartDisplay = 0.0; // pointer position in display seconds at mouse-down

    // Warp-marker drag state: the marker, the clip as it was at mouse-down (its mapping places the
    // pointer), and whether Alt slides the audio instead of moving the beat.
    std::size_t dragMarker = 0;
    std::optional<model::Clip> dragClip;
    bool dragSlidesAudio = false;
    std::optional<std::size_t> hoverMarker;
    // The source whose beats were last asked for, so a failed analysis isn't retried on every repaint.
    juce::Uuid beatsRequestedFor;

    std::optional<double> playheadSeconds;
    const RestoreRegions* restoreRegions = nullptr;

    /** Source seconds of the problem-region marker under `p` (near the bottom of the waveform), or
        nullopt. */
    std::optional<double> problemMarkerAt(juce::Point<float> p) const;
    void paintProblemRegions(juce::Graphics&) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleEditor)
};

} // namespace gedit::ui
