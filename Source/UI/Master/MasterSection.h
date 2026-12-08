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
#include "Engine/Mastering/MasteringAssistantJob.h"
#include "Model/Edit.h"
#include "UI/Master/LoudnessWidgets.h"
#include "UI/Master/MasteringControls.h"
#include "UI/Master/MasterWaveform.h"
#include "UI/Widgets/NumberBox.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** The Master section: a mastering workspace around the master device chain (the same chain the
    device view shows at the bottom of the Studio).

    Centre: big loudness readouts against the target (Integrated, Short-term, Momentary, True Peak,
    Range) on top; then the master waveform (MasterWaveform: true peaks of the Original or Mastered
    mix, gain reduction and a warning when it is heavily limited), large; then, smaller, a
    level-matched A/B switch (Original / Mastered) so a louder master doesn't just sound better, and
    the short-term loudness history with gain reduction.

    Right: the assistant. Pick a style (Club, Streaming, Loud & Punchy, Warm Vinyl, Transparent,
    Preserve Dynamics), adjust its loudness target, then "Analyse & Suggest" renders the mix,
    analyses it and proposes a chain, explained in plain English. "Apply" puts the chain on the master
    as one undo step; it is then visible and editable in the device view. Message thread. */
class MasterSection : public juce::Component, private model::Edit::Listener, private juce::Timer
{
public:
    MasterSection(model::Edit& edit, engine::AudioEngine& engine, core::JobQueue& jobs);
    ~MasterSection() override;

    /** "Show Devices" was clicked: the owner shows the master chain in the Studio's device view. */
    std::function<void()> onShowDevices;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    void editChanged() override;
    void timerCallback() override;

    void chooseStyle(engine::MasteringStyle style);
    engine::MasteringTarget getTarget() const;
    void analyse();
    void cancelAnalysis();
    void applySuggestion();
    void updateButtons();
    void updateTargets();

    juce::Rectangle<int> getReadoutArea() const;
    juce::Rectangle<int> getCentreArea() const;
    juce::Rectangle<int> getAbArea() const;
    juce::Rectangle<int> getSideArea() const;
    /** The assistant column below the analyse button: the summary, the Apply / Show Devices row and
        the device controls. */
    struct SideLayout
    {
        juce::Rectangle<int> summary, buttons, controls;
    };
    SideLayout getSideLayout() const;
    juce::Rectangle<int> getSummaryArea() const;
    void paintReadouts(juce::Graphics&, juce::Rectangle<int> area) const;
    void paintSummary(juce::Graphics&, juce::Rectangle<int> area) const;

    model::Edit& edit;
    engine::AudioEngine& engine;
    core::JobQueue& jobs;

    engine::MasterMeters meters;
    int historyTick = 0;

    MasterWaveform waveform;
    LoudnessHistory history;
    GainReductionMeter gainReduction;
    ToggleTextButton originalButton, masteredButton, levelMatchButton;
    juce::TextButton resetButton{"Reset"};

    juce::OwnedArray<ToggleTextButton> styleButtons;
    engine::MasteringStyle style = engine::MasteringStyle::streaming;
    NumberBox targetLufs, targetTruePeak;
    juce::TextButton analyseButton{"Analyse & Suggest"};
    juce::TextButton applyButton{"Apply to Master"};
    juce::TextButton showDevicesButton{"Show Devices"};
    juce::TextButton addChainButton{"Add Mastering Chain"};

    core::JobQueue::JobId analysisJob = 0;
    double progress = 0.0;
    juce::String status;
    std::shared_ptr<const engine::MasteringSuggestion> suggestion;
    bool suggestionApplied = false;

    MasteringControls controls; // the master devices' knobs and the EQ, under the assistant

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterSection)
};

} // namespace gedit::ui
