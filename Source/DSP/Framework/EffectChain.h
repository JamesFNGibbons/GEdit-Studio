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

#include "DSP/Framework/Effect.h"
#include "DSP/Framework/EffectRegistry.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <memory>
#include <vector>

namespace gedit::dsp
{

/** An ordered list of effects processed in series, each in a slot with its own click-free bypass switch.

    Threading:
    - Structural changes (add, insert, remove, move, clear, setState) and prepare/reset happen on the message thread
      and must never overlap process(). The chain does no locking of its own: the engine is expected to build a chain
      on the message thread and hand it to the audio thread as a finished object through core::LockFreePublisher,
      making a new chain for each structural change rather than editing one that is playing.
    - Bypass flags are atomics and may be switched from any thread while the chain plays.
    - Effect parameters may be set from any thread (see Parameter).

    Bypass: each slot keeps a smoothed wet amount (0 = bypassed, 1 = active) that ramps over bypassRampSeconds. While
    it ramps, the slot saves the dry input to a buffer allocated in prepare(), processes the effect and crossfades
    dry → wet, so switching never clicks. A fully bypassed effect isn't processed at all. If a block is larger than
    the prepared maximum the slot switches instantly instead (and asserts). Bypassing does not delay the dry signal,
    so latency reporting stays constant: getLatencySamples() includes bypassed slots. */
class EffectChain
{
public:
    /** Length of the bypass crossfade. */
    static constexpr double bypassRampSeconds = 0.01;

    EffectChain() = default;
    ~EffectChain();

    //==================================================================================================================
    /** Number of slots. Any thread (stable while the structure doesn't change). */
    int size() const noexcept { return static_cast<int>(slots.size()); }

    /** The effect in slot `index` (0 ≤ index < size()). Message thread; the audio thread only via process(). */
    Effect& getEffect(int index) const noexcept;

    /** Appends an effect and returns it. If the chain is prepared, the effect is prepared with the same spec.
        Message thread, not while processing. */
    Effect& add(std::unique_ptr<Effect> effect);

    /** Inserts an effect before slot `index` (clamped to [0, size()]) and returns it. Prepares it if the chain is
        prepared. Message thread, not while processing. */
    Effect& insert(int index, std::unique_ptr<Effect> effect);

    /** Removes slot `index` and hands its effect back (nullptr for a bad index). Message thread, not while
        processing. */
    std::unique_ptr<Effect> remove(int index);

    /** Moves the slot at `fromIndex` so it ends up at `toIndex` (both clamped), keeping its bypass state. Message
        thread, not while processing. */
    void move(int fromIndex, int toIndex);

    /** Removes every slot. Message thread, not while processing. */
    void clear();

    //==================================================================================================================
    /** Bypasses or re-enables slot `index`; the change crossfades over bypassRampSeconds. Lock-free. Any thread
        (the slot must exist). */
    void setBypassed(int index, bool shouldBeBypassed) noexcept;

    /** True if slot `index` is set to bypassed (the crossfade may still be running). Any thread. */
    bool isBypassed(int index) const noexcept;

    //==================================================================================================================
    /** Prepares every effect and allocates the bypass crossfade buffers. Message thread, not while processing. */
    void prepare(const juce::dsp::ProcessSpec& spec);

    /** Resets every effect and snaps every bypass crossfade to its end. Never concurrently with process(). */
    void reset();

    /** Runs the block through every slot in order. Does nothing if `context.isBypassed`. Real-time safe. Audio
        thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept;

    /** Total latency of the chain: the sum over all slots, bypassed or not. Any thread. */
    int getLatencySamples() const noexcept;

    /** Longest tail of any slot, in seconds. Any thread. */
    double getTailSeconds() const noexcept;

    //==================================================================================================================
    /** Type of the tree written by getState(). */
    static const juce::Identifier stateType;

    /** Saves the chain as an `EffectChain` tree with one `Slot` child {bypassed} per slot, each holding the effect's
        `Effect` state. Message thread. */
    juce::ValueTree getState() const;

    /** Replaces the whole chain with the one saved in `state`, creating effects through `registry`. Effects whose id
        is unknown are left out, and effects whose settings don't load keep their defaults; either way the rest of the
        chain is loaded and a failed Result names the problems. Fails without changing anything if `state` isn't an
        `EffectChain` tree. Prepares the new effects if the chain is prepared. Message thread, not while processing. */
    juce::Result setState(const juce::ValueTree& state, const EffectRegistry& registry = EffectRegistry::instance());

private:
    struct Slot
    {
        std::unique_ptr<Effect> effect;
        std::atomic<bool> bypassed{false};
        juce::SmoothedValue<float> wet{1.0f};
        juce::AudioBuffer<float> dryBuffer;
    };

    void prepareSlot(Slot& slot);
    static void processSlot(Slot& slot, juce::dsp::AudioBlock<float>& block) noexcept;

    std::vector<std::unique_ptr<Slot>> slots;
    juce::dsp::ProcessSpec processSpec{0.0, 0, 0};
    bool prepared = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectChain)
};

} // namespace gedit::dsp
