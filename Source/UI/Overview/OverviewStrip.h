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

/** A Serato-style overview of the whole composition: one waveform of the full mix (every track,
    with clip placement, volume, pan, mute, solo and the master volume) from bar 1 to the end of the
    last clip, coloured by frequency (red lows, green mids, blue highs, blended additively), with a
    bar / phrase grid, the playhead and a box showing what the arrangement has in view.

    The mix comes from engine::OverviewRenderJob, i.e. the same renderer as playback and export, so
    transients sit against the grid exactly as they will in the exported file. It is rebuilt in the
    background a moment after the edit last changed (debounced); a newer change cancels a render
    still running, and the previous picture stays up until the new one is ready. While hidden it
    doesn't render; it catches up when shown again.

    Mouse: click or drag to move the playhead and insert marker (snapped to the grid unless Cmd is
    held); drag the box to scroll the arrangement; hovering shows a magnified bar around the pointer
    at full analysis resolution (a few ms per pixel), to check that kicks sit on the beat.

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

    /** The timeline range the arrangement has in view (beats), for the view box; nullopt hides it.
        Polled while the strip is visible. */
    std::function<std::optional<model::BeatRange>()> getVisibleRange;
    /** Asks the arrangement to scroll so its view starts at `startBeat`. */
    std::function<void(double startBeat)> onScrollRequested;

    /** True while a render is queued or running. */
    bool isRendering() const;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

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
    juce::Rectangle<float> getViewBox() const;
    juce::Rectangle<float> getLoupeBounds() const;
    void paintLoupe(juce::Graphics&) const;
    void seekTo(float x, const juce::ModifierKeys&);

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;

    std::shared_ptr<const engine::OverviewResult> current;
    juce::Image image; // waveform + grid, at the display's pixel scale
    float waveformGain = 1.0f;

    double playheadBeats = 0.0;
    std::optional<model::BeatRange> visibleRange;
    std::optional<float> hoverX;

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
