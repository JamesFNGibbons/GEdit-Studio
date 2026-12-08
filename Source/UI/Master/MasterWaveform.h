/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include "Core/Jobs/JobQueue.h"
#include "Engine/Mastering/MasterPreviewJob.h"
#include "Model/Edit.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** The Master tab's waveform: the whole mix as DJ software shows it, so you can see what the master
    chain does to the peaks and troughs and whether it is squashing them.

    - The real peaks and troughs (min/max of the samples, from engine::WaveformPeaks) on a linear
      amplitude scale (dB optional), with the RMS body inside them, the zero, 0 dBFS and limiter
      ceiling lines, and everything at or over the ceiling in red. Deep zoom draws each 64-sample
      bucket as a block: the real extremes, never interpolated.
    - Shows the Original or the Mastered mix, following the A/B switch. Overlay puts the original
      behind the mastered as a ghost at the same scale (not level-matched), so flattened peaks show.
    - A gain-reduction lane (shaded where it passes 3 dB), the crest factor of the visible section
      and the track's PLR, and a warning badge when the master is heavily limited.
    - Optional low/mid/high colouring, like Rekordbox's RGB waveform.
    - Scroll to zoom around the mouse, drag to scroll, click to move the playhead, double-click to
      see the whole track; the overview strip shows and moves the visible range.

    Re-rendered in the background (engine::MasterPreviewJob on its own queue) about 600 ms after the
    arrangement or the master chain last changed; stale renders are cancelled and the old picture
    stays up, marked "Updating...", until the new one arrives. Message thread. */
class MasterWaveform : public juce::Component,
                       public juce::SettableTooltipClient,
                       private model::Edit::Listener,
                       private juce::Timer
{
public:
    MasterWaveform(model::Edit& edit, engine::AudioEngine& engine);
    ~MasterWaveform() override;

    /** The preview on show (null before the first render). */
    std::shared_ptr<const engine::MasterPreview> getPreview() const noexcept { return preview; }

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Call when the section holding this waveform is shown or hidden: a component is not told when an
        ancestor's visibility changes, and a render waits until the waveform is on screen. */
    void showingChanged() { updateTimer(); }
    void parentHierarchyChanged() override;

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;

private:
    void editChanged() override;
    void timerCallback() override;

    // --- rendering ------------------------------------------------------------------------------
    void scheduleRender();
    void startRender();
    void setPreview(std::shared_ptr<const engine::MasterPreview> next);
    void updateTimer();

    // --- view -----------------------------------------------------------------------------------
    bool showingOriginal() const noexcept;
    const engine::MasterPreviewVersion* getShownVersion() const noexcept;
    double getTotalSamples() const noexcept;
    double getMinViewLength() const noexcept;
    void setView(double start, double length);
    void zoomAround(float x, double factor);
    void centreViewOn(float overviewX);
    double sampleAtX(float x) const noexcept;
    void seekTo(double sample);
    double getPlayheadSample() const noexcept;
    void updateReadout();
    void updateButtons();

    juce::Rectangle<int> getToolbarArea() const;
    juce::Rectangle<int> getWaveArea() const;
    juce::Rectangle<int> getReductionArea() const;
    juce::Rectangle<int> getOverviewArea() const;

    // --- painting -------------------------------------------------------------------------------
    /** How a version is drawn. */
    enum class Style
    {
        normal,
        ghost
    };
    float yFor(float value, float centre, float halfHeight) const noexcept;
    void paintWave(juce::Graphics&, juce::Rectangle<int> area) const;
    void paintVersion(juce::Graphics&, juce::Rectangle<int> area, const engine::MasterPreviewVersion&, Style) const;
    void paintColumn(juce::Graphics&, juce::Rectangle<int> area, float x0, float x1,
                     const engine::WaveformPeaks::Bucket&, juce::Colour peak, juce::Colour rms, Style) const;
    void paintReduction(juce::Graphics&, juce::Rectangle<int> area) const;
    void paintOverview(juce::Graphics&, juce::Rectangle<int> area) const;
    void paintToolbar(juce::Graphics&, juce::Rectangle<int> area) const;
    float xForSample(double sample, juce::Rectangle<int> area) const noexcept;

    model::Edit& edit;
    engine::AudioEngine& engine;

    std::shared_ptr<const engine::MasterPreview> preview;
    engine::OverCompression assessment;
    float amplitudeTop = 1.0f; ///< linear amplitude at the top of the waveform
    float ceilingGain = 1.0f;  ///< linear; samples at or above it are drawn red
    juce::String readout;      ///< crest of the visible section and the track's PLR

    ToggleTextButton overlayButton, dbButton, colourButton;
    bool overlay = false, dbScale = false, bandColours = false;

    // The view, in samples of the preview.
    double viewStart = 0.0, viewLength = 0.0;
    float lastPlayheadX = -1.0f, lastOverviewPlayheadX = -1.0f;

    // Mouse
    enum class Drag
    {
        none,
        wave,
        overview
    };
    Drag drag = Drag::none;
    bool dragMoved = false;
    double dragStartView = 0.0;

    // Change detection: the project state without the A/B switch and the loop brace (neither changes
    // what is rendered), and whether the A/B switch is on Original.
    model::Edit::ProjectState renderedState;
    bool bypassed = false;
    bool renderPending = true;
    juce::String renderError; // why the last render failed, shown in place of the waveform

    core::JobQueue::JobId renderJob = 0;
    juce::uint32 generation = 0;
    juce::TimedCallback debounce{[this] { startRender(); }};
    // Last, so it is destroyed first: no job callback can reach a half-destroyed view.
    core::JobQueue jobs{1};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterWaveform)
};

} // namespace gedit::ui
