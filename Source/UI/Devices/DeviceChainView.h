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
#include "UI/Devices/DeviceCard.h"
#include "UI/Master/LoudnessWidgets.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>
#include <vector>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** One chain of devices, left to right in signal order, like Ableton's Device View: a header naming the
    track (or "Master") with a "+" menu of devices, the cards (scrolling sideways when they don't fit),
    and a drop slot at the end. Drag a card's title bar to reorder; drop a device from the browser
    anywhere along the chain to insert it there. The master chain also shows its loudness (LUFS, true
    peak, range) and gain reduction on the right edge, and an A/B switch in the header.

    Follows the Edit (cards are kept while their slot exists, so a knob drag isn't interrupted).
    Message thread. */
class DeviceChainView : public juce::Component,
                        public juce::DragAndDropTarget,
                        private model::Edit::Listener,
                        private juce::Timer
{
public:
    DeviceChainView(model::Edit& edit, engine::AudioEngine& engine,
                    const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());
    ~DeviceChainView() override;

    /** Show a chain, or nothing ("select a track"). */
    void setTarget(std::optional<model::ChainTarget> target);
    std::optional<model::ChainTarget> getTarget() const { return target; }

    /** Add a device of `typeId` at the end of the chain shown. */
    void addDevice(const juce::String& typeId);

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

    // DragAndDropTarget
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

private:
    void editChanged() override;
    void timerCallback() override;
    void updateCards();
    void updateHeader();
    void showAddMenu();
    int insertIndexAt(juce::Point<int> positionInThis) const;
    std::optional<juce::Uuid> slotFromDrag(const juce::var& description) const;

    model::Edit& edit;
    engine::AudioEngine& engine;
    const dsp::EffectRegistry& registry;
    std::optional<model::ChainTarget> target;

    juce::String title;
    juce::TextButton addButton{"+"};
    ToggleTextButton abButton;
    juce::Viewport viewport;
    juce::Component holder;        // the cards and the drop slot, inside the viewport
    juce::Rectangle<int> dropSlot; // in holder coordinates
    std::vector<std::unique_ptr<DeviceCard>> cards;
    LoudnessReadout loudness;
    GainReductionMeter gainReduction;
    int dropIndex = -1; // where a dragged device would land, or -1

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeviceChainView)
};

} // namespace gedit::ui
