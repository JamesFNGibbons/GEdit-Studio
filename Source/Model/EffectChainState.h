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

#include <juce_data_structures/juce_data_structures.h>

#include <optional>
#include <vector>

namespace gedit::model
{

/** One device (audio effect) in a track's or the master's chain, as the document stores it.

    The model knows nothing about DSP: a slot is the effect's stable type id (a dsp::EffectDescriptor id
    such as "gedit.eq"), whether it is switched on, and the state tree the effect saved
    (dsp::Effect::getState). The engine builds real effects from it; the UI shows it as a device card.

    `state` is treated as immutable: Edit stores its own deep copy and nothing ever changes a tree in
    place, so a slot can be copied cheaply (the tree is shared) and handed to other threads. An invalid
    tree means "the effect's defaults". */
struct EffectSlot
{
    /** Identifies the slot within its chain; stays the same when the slot is moved or edited. */
    juce::Uuid id;
    /** The effect type, e.g. "gedit.eq". Kept even if this build doesn't know the type, so a project
        saved by a build with more effects round-trips. */
    juce::String typeId;
    /** Off: the device is bypassed (the engine crossfades it out, so switching never clicks). */
    bool enabled = true;
    /** The effect's saved state (an `Effect` tree), or invalid for its defaults. */
    juce::ValueTree state;

    /** Content comparison (the trees by value, not identity), for change detection. */
    bool operator==(const EffectSlot& other) const
    {
        return id == other.id && typeId == other.typeId && enabled == other.enabled &&
               state.isEquivalentTo(other.state);
    }
};

/** An ordered chain of devices, processed first to last. Tracks run theirs pre-fader (after the clips,
    before volume and pan); the master runs its own after the track mix and the master volume. */
struct EffectChainState
{
    std::vector<EffectSlot> slots;

    bool isEmpty() const noexcept { return slots.empty(); }

    /** The slot with `slotId`, or nullptr. */
    const EffectSlot* find(const juce::Uuid& slotId) const noexcept
    {
        for (const auto& s : slots)
            if (s.id == slotId)
                return &s;
        return nullptr;
    }

    /** Index of the slot with `slotId`, or nullopt. */
    std::optional<int> indexOf(const juce::Uuid& slotId) const noexcept
    {
        for (size_t i = 0; i < slots.size(); ++i)
            if (slots[i].id == slotId)
                return static_cast<int>(i);
        return std::nullopt;
    }

    /** True if both chains hold the same devices (ids and types) in the same order, whatever their
        settings: the engine can then update its running effects instead of building new ones. */
    bool hasSameStructureAs(const EffectChainState& other) const noexcept
    {
        if (slots.size() != other.slots.size())
            return false;
        for (size_t i = 0; i < slots.size(); ++i)
            if (slots[i].id != other.slots[i].id || slots[i].typeId != other.slots[i].typeId)
                return false;
        return true;
    }

    bool operator==(const EffectChainState&) const = default;
};

/** Which chain an Edit device operation acts on: a track's (by id) or the master's (a null id). */
struct ChainTarget
{
    juce::Uuid trackId; ///< null: the master chain

    static ChainTarget master() { return ChainTarget{juce::Uuid::null()}; }
    static ChainTarget track(const juce::Uuid& id) { return ChainTarget{id}; }
    bool isMaster() const noexcept { return trackId.isNull(); }

    bool operator==(const ChainTarget&) const = default;
};

} // namespace gedit::model
