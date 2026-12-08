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

#include "Model/Edit.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::dsp::analysis
{
class SpectrumAnalyser;
}

namespace gedit::ui
{

/** The Master tab's device controls: a scrollable column of compact sections, one per mastering
    device in chain order (EQ, Compressor, Multiband, Width, Saturation, Limiter), in the style of a
    mastering suite. Each has a header (name, on/off, a gain-reduction meter where it applies) over
    knobs with value readouts; the EQ section is an EqEditor with a live spectrum analyser behind it
    (the mix into the master chain dim, the chain's output bright).

    The controls edit the same master chain as the device view: each section keeps its own copy of
    its effect, and every change is stored through model::Edit::setDeviceState inside a gesture (a
    knob drag is one undo step), which the engine applies to the running chain. A device the chain
    doesn't have is shown greyed with an "Add" button that inserts it in chain order. The column
    follows the chain through an Edit listener (undo, the assistant's Apply, the device view).

    The analyser and meters only run while setActive(true): the owner turns them on while the Master
    tab shows, which also turns on the engine's spectrum tap. Message thread. */
class MasteringControls : public juce::Component, private model::Edit::Listener, private juce::Timer
{
public:
    MasteringControls(model::Edit& edit, engine::AudioEngine& engine);
    ~MasteringControls() override;

    /** Run the analyser and gain-reduction meters (and the engine's spectrum tap) or stop them. */
    void setActive(bool shouldBeActive);
    bool isActive() const noexcept { return active; }

    // --- the layout, public for tests --------------------------------------------------------------
    enum class ControlKind
    {
        knob,
        toggle,
        choice
    };
    /** One control in a device section: which parameter it edits and how it is shown. */
    struct ControlSpec
    {
        const char* parameterId;
        const char* label;
        ControlKind kind;
        int group = 0; ///< 0: the section's main area; 1-3: the multiband's Low, Mid and High columns
    };
    /** The mastering device types, in master chain order. */
    static const std::vector<juce::String>& deviceOrder();
    /** The controls a section shows for device type `typeId` (none for other types). */
    static std::vector<ControlSpec> controlsFor(const juce::String& typeId);
    /** Where a new device of type `typeId` goes in `chain` to keep the mastering order: before the
        first device that comes after it in deviceOrder(), else at the end. */
    static int insertIndexFor(const model::EffectChainState& chain, const juce::String& typeId);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Section;

    void editChanged() override;
    void timerCallback() override;
    void updateFromChain();
    void layoutSections();
    void setTilt(bool on);

    model::Edit& edit;
    engine::AudioEngine& engine;

    std::unique_ptr<dsp::analysis::SpectrumAnalyser> preAnalyser, postAnalyser;
    std::vector<float> tapBuffer;
    double lastFrameMs = 0.0;
    bool active = false;

    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<Section>> sections;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasteringControls)
};

} // namespace gedit::ui
