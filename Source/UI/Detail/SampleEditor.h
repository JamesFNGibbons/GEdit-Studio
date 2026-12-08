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
    - the playhead, mapped into source time, while the focused clip is the one playing.

    Every drag is folded into a single undo step via Edit::beginGesture/endGesture.
    Mouse: wheel scrolls, Cmd+wheel or pinch zooms around the pointer, dragging empty space
    scrolls, double-click zooms to fit. */
class SampleEditor : public juce::Component, private juce::Timer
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

private:
    enum class Target
    {
        none,
        clipStart,
        clipEnd,
        firstBeat,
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

    float secondsToX(double seconds) const;
    double xToSeconds(float x) const;
    void setViewRange(double start, double end);
    void zoomAround(double anchorSeconds, double factor);

    Target hitTestTarget(juce::Point<float>) const;
    void updateCursor(Target);

    /** Source-time position of the playhead if the focused clip is playing, else nullopt. */
    std::optional<double> computePlayheadSeconds() const;

    void paintGrid(juce::Graphics&) const;
    void paintRegion(juce::Graphics&, const model::Clip&) const;
    void paintFirstBeatMarker(juce::Graphics&) const;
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

    std::optional<double> playheadSeconds;
    const RestoreRegions* restoreRegions = nullptr;

    /** Source seconds of the problem-region marker under `p` (near the bottom of the waveform), or
        nullopt. */
    std::optional<double> problemMarkerAt(juce::Point<float> p) const;
    void paintProblemRegions(juce::Graphics&) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleEditor)
};

} // namespace gedit::ui
