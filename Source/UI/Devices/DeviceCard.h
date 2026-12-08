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

#include "DSP/Framework/EffectRegistry.h"
#include "Model/Edit.h"
#include "UI/Devices/ParameterControl.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace gedit::ui
{

class EqEditor;

/** One device in the device view, like an Ableton device: a title bar (drag it to reorder, the power
    switch, the name, a remove button) over generic controls built from the effect's ParameterSet (see
    ParameterControl). GEdit's EQ shows an EqEditor (drag its bands); another EQ shows its frequency
    response, computed from its band parameters with the biquad maths in engine::mastering.

    The card keeps its own copy of the effect, never processed, for the parameter list, ranges and text.
    A control change sets that copy, then stores its state through model::Edit::setDeviceState (a knob
    drag is one undo step); the engine hears of it like any other edit. A device whose type isn't in
    this build shows a placeholder and keeps its saved settings. Message thread. */
class DeviceCard : public juce::Component
{
public:
    DeviceCard(model::Edit& edit, model::ChainTarget target, const model::EffectSlot& slot,
               const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());
    ~DeviceCard() override;

    /** Show the slot's current settings (after any edit, including undo). */
    void setSlot(const model::EffectSlot& slot);
    const juce::Uuid& getSlotId() const noexcept { return slotId; }

    /** The width the card wants for its controls. */
    int getPreferredWidth() const noexcept { return preferredWidth; }

    /** Description used for drag and drop of a card being reordered. */
    static juce::String dragDescriptionFor(const juce::Uuid& slotId) { return "gedit-slot:" + slotId.toString(); }

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    class EqCurve;

    void storeState();
    void layoutControls(juce::Rectangle<int> area);
    juce::Rectangle<int> getTitleArea() const;

    model::Edit& edit;
    const model::ChainTarget target;
    const juce::Uuid slotId;
    const juce::String typeId;
    juce::String title;
    bool enabled = true;

    std::unique_ptr<dsp::Effect> effect; // the card's own copy; null if the type isn't in this build
    std::vector<std::unique_ptr<ParameterControl>> controls;
    std::unique_ptr<EqCurve> eqCurve;
    std::unique_ptr<EqEditor> eqEditor; // GEdit's own EQ, instead of the read-only curve
    ToggleTextButton power;
    juce::TextButton removeButton;
    int preferredWidth = 0;
    bool dragging = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeviceCard)
};

} // namespace gedit::ui
