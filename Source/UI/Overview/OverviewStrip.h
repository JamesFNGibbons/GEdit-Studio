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
#include "Engine/OverviewRenderJob.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Overview/OverviewLayout.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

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
    void setResult(std::shared_ptr<const engine::OverviewResult> result);

    /** The geometry for the shown result (or the live edit before the first result). */
    OverviewLayout getLayout() const;
    double getSecondsPerBeat() const;
    /** Draw the waveform and the grid into `image` at the display's scale. */
    void rebuildImage();
    void drawGrid(juce::Graphics&, const OverviewLayout&, float height) const;
    void seekTo(float x, const juce::ModifierKeys&);
    juce::Rectangle<float> getViewBox() const;
    void showModeMenu();
    void requestMode(bool follow);

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;

    std::shared_ptr<const engine::OverviewResult> current;
    juce::Image image; // waveform + grid, at the display's pixel scale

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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OverviewStrip)
};

} // namespace gedit::ui
