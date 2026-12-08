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

#include "Engine/AudioEngine.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Master/LoudnessWidgets.h"
#include "UI/Sections/SectionSwitcher.h"
#include "UI/Widgets/IconButton.h"
#include "UI/Widgets/LevelMeter.h"
#include "UI/Widgets/NumberBox.h"
#include "UI/Widgets/TimeField.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::ui
{

/** The strip across the top of the window, laid out like Ableton's control bar:

    left   TAP | tempo | /2 x2 | time signature | metronome | grid quantise | crossfade drops
    centre position | play stop loop | loop start | loop length
    right  section switcher | follow | CPU | output meter

    Model-backed controls (tempo, loop, grid, follow) refresh from Edit / EditorState
    notifications, so undo/redo shows up immediately. Engine readouts (position, play state,
    CPU, meters) are polled by a ~30 Hz timer.

    Preferred height: theme::controlBarHeight. */
class ControlBar : public juce::Component,
                   private model::Edit::Listener,
                   private juce::ChangeListener,
                   private juce::Timer
{
public:
    ControlBar(model::Edit&, model::EditorState&, engine::AudioEngine&);
    ~ControlBar() override;

    /** Play / Stop button actions. Integration decides the semantics (e.g. start from the insert
        marker). If unset, the buttons call engine.play() / engine.stop() directly. */
    std::function<void()> onPlay;
    std::function<void()> onStop;

    /** A section was picked in the section switcher. The owner switches and calls setSection(). */
    std::function<void(Section)> onSectionChosen;
    /** The user changed the project tempo here (typed, dragged, tapped, halved or doubled), once per change:
        after a drag ends, not on every step. Gets the tempo before and after. */
    std::function<void(double oldBpm, double newBpm)> onTempoChangedByUser;
    /** Show `section` as the current one in the section switcher. */
    void setSection(Section section);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    // Model / engine callbacks.
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void refreshFromEdit();
    void refreshFromEditorState();
    void refreshTransport();

    // Actions.
    void tapTempo();
    void scaleTempo(double factor);
    void setLoopFromFields(double start, double length);
    /** Position shown in the position field: the playhead while playing, else the insert marker. */
    double getDisplayPositionBeats() const;

    model::Edit& edit;
    model::EditorState& editorState;
    engine::AudioEngine& engine;

    // Left group.
    juce::TextButton tapButton{"TAP"};
    NumberBox tempoBox;
    juce::TextButton halveButton, doubleButton;
    juce::Label timeSignature;
    IconButton metronomeButton;
    juce::TextButton quantiseButton{"Q"};
    juce::ComboBox gridBox;
    juce::TextButton crossfadeButton{"XF"};

    // Centre group.
    TimeField positionField{TimeField::Mode::position};
    IconButton playButton, stopButton, loopButton;
    TimeField loopStartField{TimeField::Mode::position};
    TimeField loopLengthField{TimeField::Mode::length};

    // Right group.
    SectionSwitcher sectionSwitcher;
    juce::TextButton followButton{"Follow"};
    juce::Label cpuLabel;
    LevelMeter meter;
    /** The master's integrated loudness and true peak (after the master devices). */
    LoudnessReadout loudness{engine, LoudnessReadout::Layout::compact};

    // Group bounds, remembered for painting the subtle dividers between groups.
    juce::Array<int> dividerXs;

    juce::Array<double> tapTimesMs;
    int lastCpuPercent = -1;
    bool tempoDragging = false;
    double tempoBeforeDrag = 0.0;
    /** Set the project tempo from a control and tell onTempoChangedByUser (unless mid-drag). */
    void changeTempo(double bpm);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlBar)
};

} // namespace gedit::ui
