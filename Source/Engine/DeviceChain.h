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

#include "DSP/Framework/EffectChain.h"
#include "DSP/Framework/EffectRegistry.h"
#include "Model/EffectChainState.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <initializer_list>
#include <vector>

namespace gedit::engine
{

/** The running effects of one model::EffectChainState (a track's devices or the master's): real
    dsp::Effect instances in a dsp::EffectChain, prepared for stereo at one sample rate.

    Lifecycle: built and prepared off the audio thread (the constructor), then processed by exactly
    one thread at a time: the audio callback (through the snapshot AudioEngine publishes) or an
    offline render. While it plays, update() pushes new settings from the message thread into the
    running effects without rebuilding them: parameter values go through each dsp::Parameter's atomic
    target (smoothed on the audio thread) and on/off through EffectChain's atomic bypass. A change of
    structure (devices added, removed, moved) needs a new DeviceChain: see canUpdateTo().

    Devices whose type this build doesn't know (or that fail to create) are left out: the audio
    passes through where they would be, and their saved state is kept in the model. */
class DeviceChain
{
public:
    /** Builds and prepares the effects. `maxBlockSize` is the largest block process() is given in one
        piece (it splits bigger ones). Message thread or a worker thread; never the audio thread. */
    DeviceChain(const model::EffectChainState& state, double sampleRate, int maxBlockSize,
                const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

    /** True if `state` has the same devices in the same order as the chain was built from, so
        update() can apply it. Message thread. */
    bool canUpdateTo(const model::EffectChainState& state) const noexcept;

    /** Applies the settings in `state` (same structure, see canUpdateTo) to the running effects.
        Lock-free for the audio thread. Message thread. */
    void update(const model::EffectChainState& state);

    /** Runs channels 0 and 1 of `buffer` from `startSample` for `numSamples` samples through the chain,
        in place. Real-time safe. One thread at a time (normally the audio thread). */
    void process(juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept;

    /** Processes a whole buffer offline, in blocks of the prepared size, and compensates the chain's
        latency exactly: the first getLatencySamples() output samples are dropped and the end is
        flushed with silence, so the result lines up with the input sample for sample. Allocates.
        Worker thread (not while anything else processes this chain). */
    void processOffline(juce::AudioBuffer<float>& buffer);

    /** True if there are no running effects. Any thread. */
    bool isEmpty() const noexcept { return chain.size() == 0; }
    /** Total latency of the running effects, in samples. Any thread. */
    int getLatencySamples() const noexcept { return chain.getLatencySamples(); }
    /** Longest effect tail, in seconds. Any thread. */
    double getTailSeconds() const noexcept { return chain.getTailSeconds(); }
    /** Sum of the active effects' gain reduction (dB, 0 or negative), for meters. Any thread. */
    float getGainReductionDb() const noexcept;
    /** The gain reduction of the device in model slot `slotIndex` (dB, 0 or negative); 0 for a slot
        that is switched off, left out or out of range. Real-time safe. Any thread. */
    float getGainReductionDb(int slotIndex) const noexcept;
    double getSampleRate() const noexcept { return sampleRate; }
    int getMaxBlockSize() const noexcept { return maxBlockSize; }

    /** Sets each of `effect`'s parameters to its value in `effectState` (an `Effect` tree; parameters
        it doesn't mention, or an invalid tree, go to their defaults) without passing through the
        defaults first, so it is safe while the effect plays. State saved by another version of the
        effect is loaded with dsp::Effect::setState instead. Message thread. */
    static void applyState(dsp::Effect& effect, const juce::ValueTree& effectState);

    /** The parameter of `set` whose id or name matches one of `candidates` (case and punctuation
        ignored), or nullptr. Used where code sets another effect's parameters by meaning (the
        mastering assistant, loudness-normalised export). Any thread except the audio thread. */
    static dsp::Parameter* findParameter(const dsp::ParameterSet& set, std::initializer_list<const char*> candidates);

private:
    model::EffectChainState builtFrom;
    std::vector<int> effectIndexOfSlot; ///< per model slot: its index in `chain`, or -1 if left out
    dsp::EffectChain chain;
    double sampleRate;
    int maxBlockSize;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeviceChain)
};

} // namespace gedit::engine
