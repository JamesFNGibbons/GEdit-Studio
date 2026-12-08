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

#include "AI/Stems.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

namespace gedit::engine
{
class StemPreview;
}

namespace gedit::ui
{

/** Live previews of a running stem separation, under the Stems panel's progress bar: one row per
    stem with its colour chip and name, a waveform that fills in left to right as the separator
    writes it (the part still to come dim, a bright "generating" edge where it has got to) and a
    play/stop button to audition what is done so far. Clicking the waveform plays from that point
    (within the separated part). One stem plays at a time: playing one stops the others.

    It reads the engine::StemPreview the separation job fills (lock-free, see there) and repaints
    at theme::stemsPreviewFps while running or auditioning; otherwise it is idle. Playing goes
    through the callbacks (the app routes them to the engine's preview player). Message thread. */
class StemPreviewList : public juce::Component, private juce::Timer
{
public:
    StemPreviewList();
    ~StemPreviewList() override;

    /** Show `preview`'s stems, one row each (null: no rows). Stops any audition of the old one. */
    void setPreview(std::shared_ptr<const engine::StemPreview> preview);
    const std::shared_ptr<const engine::StemPreview>& getPreview() const noexcept { return preview; }
    /** Rows shown: the preview's stems. */
    size_t getNumStems() const noexcept { return static_cast<size_t>(rows.size()); }

    /** While running the rows animate; afterwards they stay as they are. */
    void setRunning(bool running);

    /** A dim line over the rows, e.g. "Added below Track 1" once the stems are in the arrangement
        (empty: none). */
    void setNote(const juce::String& note);

    /** What an empty waveform says once the separation has started but no audio has arrived yet
        (e.g. Ultra, which only writes its stems when every pass is done). Reset by setPreview(). */
    void setPendingText(const juce::String& text);

    /** Height the list needs for `numStems` rows (and the note line). */
    static int getHeightFor(size_t numStems);

    /** Forget the audition (the app stopped the preview player); the buttons go back to play. */
    void auditionStopped();

    /** Play `stem` from `startSample` (at the preview's rate). Returns false if nothing plays. */
    std::function<bool(size_t stem, juce::int64 startSample)> onAudition;
    /** Stop the audition this list started. */
    std::function<void()> onStopAudition;
    /** Seconds into the stem of the audition this list started, or nullopt once it isn't playing
        (it ended, or something else took over the preview player). Polled while auditioning. */
    std::function<std::optional<double>()> getAuditionPosition;

    void resized() override;
    void paint(juce::Graphics&) override;

private:
    class Row;
    class PlayButton;

    void timerCallback() override;
    void updateTimer();
    void rowButtonClicked(size_t stem);
    void play(size_t stem, juce::int64 startSample);
    void stop();

    std::shared_ptr<const engine::StemPreview> preview;
    juce::OwnedArray<Row> rows;
    juce::String note, pendingText;
    juce::Rectangle<int> noteArea;
    bool running = false;
    std::optional<size_t> auditioning; // the row playing, if any
    double auditionSeconds = 0.0;      // its position, for the playhead

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemPreviewList)
};

} // namespace gedit::ui
