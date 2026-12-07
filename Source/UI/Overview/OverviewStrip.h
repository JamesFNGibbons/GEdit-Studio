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

#include "Core/Jobs/JobQueue.h"
#include "Engine/OverviewDetailJob.h"
#include "Engine/OverviewRenderJob.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Overview/OverviewLayout.h"
#include "UI/Overview/OverviewSampleMapping.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** A Serato-style lane of the rendered mix (every track, with clip placement, volume, pan, mute,
    solo and the master volume), coloured by frequency (red lows, green mids, blue highs, blended
    additively), with a bar / phrase grid and the playhead. It sits directly over the arrangement's
    timeline and either shows the whole mix (with a box for what the arrangement has in view) or
    follows the arrangement's zoom and scroll, so its grid lines up with the arrangement's; either
    way you can check that the edit is in time all the way through.

    The audio comes from engine::OverviewRenderJob, i.e. the same renderer as playback and export, so
    transients sit against the grid exactly as they will in the exported file; nothing is faked or
    smoothed. It is rebuilt in the background a moment after the edit last changed (debounced); a
    newer change cancels a render still running, and the previous picture stays up until the new one
    is ready. While hidden it doesn't render; it catches up when shown again.

    Zoomed in past the bins (a bin wider than OverviewSampleMapping::maxPixelsPerBin physical pixels),
    the visible range plus a margin is rendered again sample for sample (engine::OverviewDetailJob,
    the same renderer, snapshot and audio) and drawn like a DAW at that zoom: min/max columns over
    both channels while there are several samples per pixel, and an anti-aliased line through each
    channel's samples (with dots at extreme zoom) beyond that, coloured by the band analysis and on
    the same absolute scale. It re-renders after edit changes and when the view leaves the rendered
    range; until then the previous picture stays, and the new one fades in. The image is built at the
    display's physical pixel scale and drawn 1:1.

    Mouse: click or drag to move the playhead and insert marker (snapped to the grid unless Cmd is
    held); drag the box to scroll the arrangement; right-click to choose the mode. Scrolling and pinching are handed to the arrangement (onWheel / onMagnify), which owns the
    zoom; call viewChanged() when the arrangement's view moves.

    Owned by the main component; message thread only. */
class OverviewStrip : public juce::Component,
                      public juce::SettableTooltipClient,
                      private model::Edit::Listener,
                      private juce::Timer
{
public:
    OverviewStrip(model::Edit&, model::EditorState&, engine::AudioEngine&);
    ~OverviewStrip() override;

    /** Quiet time after the last edit change before the mix is rendered again, in ms. */
    static constexpr int debounceMs = 250;

    /** The timeline range the arrangement has in view (beats); the strip shows exactly this range
        across its width. nullopt shows the whole mix. */
    std::function<std::optional<model::BeatRange>()> getVisibleRange;
    /** Scroll and pinch gestures over the strip, for the arrangement to zoom or scroll with. */
    std::function<void(const juce::MouseEvent&, const juce::MouseWheelDetails&)> onWheel;
    std::function<void(const juce::MouseEvent&, float scaleFactor)> onMagnify;

    /** Quiet time after the view last moved before a deep-zoom range is rendered, in ms. */
    static constexpr int detailDebounceMs = 60;
    /** How long a new deep-zoom picture takes to fade in, in ms. */
    static constexpr double fadeMs = 150.0;

    /** Re-read getVisibleRange() and redraw if it moved. */
    void viewChanged();

    /** true: show exactly the arrangement's view (the app's default); false: show the whole mix
        with a box for the arrangement's view. */
    void setFollowsView(bool shouldFollow);
    bool getFollowsView() const noexcept { return followsView; }
    /** Asks the owner to switch mode (e.g. from the strip's right-click menu) so it can save the
        choice; it should call setFollowsView. Without it the strip just switches. */
    std::function<void(bool follow)> onModeRequested;
    /** Asks the arrangement to scroll so its view starts at `startBeat` (dragging the box). */
    std::function<void(double startBeat)> onScrollRequested;

    /** True while a render is queued or running. */
    bool isRendering() const;
    /** True while a deep-zoom render is queued or running. */
    bool isRenderingDetail() const;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;

private:
    void editChanged() override;
    void timerCallback() override;

    /** Restart the debounce: render once the edit has been quiet for debounceMs. */
    void scheduleRender();
    /** Cancel any render in progress and start one from the engine's current playback state. */
    void startRender();
    /** Show `result`. `partial`: the waveform so far of a render still running. */
    void setResult(std::shared_ptr<const engine::OverviewResult> result, bool partial = false);

    /** The timeline seconds across the strip. */
    std::pair<double, double> getShownSeconds() const;
    /** True if the strip is zoomed in past the bins, so it wants rendered samples. */
    bool wantsDetail() const;
    /** Render the shown range sample for sample if it is wanted and not already rendered (or being
        rendered) for the current edit; after detailDebounceMs unless `now`. */
    void requestDetail(bool now);
    void startDetailRender();
    void setDetail(std::shared_ptr<const engine::OverviewDetail> newDetail);

    /** The geometry for the shown result (or the live edit before the first result). */
    OverviewLayout getLayout() const;
    double getSecondsPerBeat() const;
    /** Draw the waveform and the grid into `image` at the display's physical pixel scale. */
    void rebuildImage();
    /** Draw the rendered samples as a line through each channel (fewer than one per pixel). */
    void drawSampleLines(juce::Graphics&, const OverviewSampleMapping&, float centre, float maxHalf) const;
    void drawGrid(juce::Graphics&, const OverviewLayout&, float height) const;
    void seekTo(float x, const juce::ModifierKeys&);
    juce::Rectangle<float> getViewBox() const;
    void showModeMenu();
    void requestMode(bool follow);

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;

    std::shared_ptr<const engine::OverviewResult> current;
    // `current` is the waveform so far of a render still running. Partial results are only shown while
    // there's no finished picture (e.g. the first render of a new file), so an edit never blanks out
    // the old picture before the new one is ready.
    bool currentIsPartial = false;
    juce::Image image;       // waveform + grid, at the display's pixel scale
    float imageScale = 0.0f; // physical pixels per point that `image` was built for (0: not known yet)
    juce::Image fadingOut;   // the previous picture, fading out over a new deep-zoom one
    double fadeStartMs = 0.0;

    // The deep-zoom samples, rendered for edit generation detailEditGeneration (the previous edit's
    // stay up until the new ones arrive).
    std::shared_ptr<const engine::OverviewDetail> detail;
    int editGeneration = 0;
    int detailEditGeneration = -1;
    // The deep-zoom render in progress: its range and edit generation.
    std::pair<double, double> pendingDetailRange;
    int pendingDetailEditGeneration = -1;
    juce::TimedCallback detailDebounce{[this] { startDetailRender(); }};

    double playheadBeats = 0.0;
    std::optional<model::BeatRange> visibleRange;
    bool followsView = false;

    enum class Drag
    {
        none,
        seek,
        viewBox
    };
    Drag drag = Drag::none;
    double grabOffsetBeats = 0.0;

    bool renderPending = false; // the edit changed while hidden
    juce::TimedCallback debounce{[this] { startRender(); }};

    // Last, so it is destroyed first: no completion callback can arrive once anything above is gone.
    // The overview has its own worker so it never waits behind an export or tempo analysis, and so
    // its frequent renders don't show up in the app's job status.
    core::JobQueue jobs{1};
    core::JobQueue::JobId renderJob = 0;
    int generation = 0;
    // Deep-zoom renders get their own worker so they never wait behind a long whole-mix render.
    core::JobQueue detailJobs{1};
    core::JobQueue::JobId detailJob = 0;
    int detailGeneration = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OverviewStrip)
};

} // namespace gedit::ui
