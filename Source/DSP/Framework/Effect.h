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

#include "DSP/Framework/EffectDescriptor.h"
#include "DSP/Framework/ParameterSet.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>

namespace gedit::dsp
{

/** Base class of every audio effect: a real-time processor with a descriptor, a ParameterSet and savable state.

    Owned by whoever builds the processing graph (an EffectChain, the engine). Lifecycle: construct and set up
    parameters on the message thread, prepare() before processing, then process() on the audio thread.
    prepare() and reset() must not run while process() does. Parameter values may be changed from any thread at any
    time; the effect reads them through each Parameter's smoother.

    A subclass:
    - exposes `static const EffectDescriptor& descriptor()` (returning a function-local static) and returns it from
      getDescriptor();
    - adds its parameters to parameters() in its constructor and keeps the references;
    - allocates in prepareEffect(), clears its DSP state in resetEffect() and never allocates, locks or does I/O in
      process();
    - registers itself with GEDIT_REGISTER_EFFECT (see EffectRegistry.h). */
class Effect
{
public:
    virtual ~Effect() = default;

    /** The effect type's static descriptor. Any thread. */
    virtual const EffectDescriptor& getDescriptor() const = 0;

    //==================================================================================================================
    /** Stores `spec`, prepares every parameter's smoother for its sample rate and calls prepareEffect(). Message thread
        (or the engine's setup thread), never while process() runs. */
    void prepare(const juce::dsp::ProcessSpec& spec);

    /** Snaps every parameter's smoother to its target and calls resetEffect() to clear delay lines, filters and the
        like. Use after a seek or a discontinuity. Never concurrently with process(). Real-time safe if the subclass's
        resetEffect() is. */
    void reset();

    /** Processes one block in place. Must not allocate, lock, log or do I/O; must handle any block size up to the
        prepared maximum and any channel count up to the prepared one. Audio thread. */
    virtual void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept = 0;

    /** Delay the effect adds, in samples, at the prepared sample rate. Any thread. */
    virtual int getLatencySamples() const noexcept { return 0; }

    /** How much the effect is turning the signal down right now, in dB (0 or negative), for gain-reduction
        meters. Dynamics effects (compressors, limiters) override it, storing the value in an atomic from
        process(); the default is 0. Any thread. */
    virtual float getGainReductionDb() const noexcept { return 0.0f; }

    /** How long the effect keeps producing output after its input falls silent (reverb tails etc.). Any thread. */
    virtual double getTailSeconds() const noexcept { return 0.0; }

    /** The spec passed to the last prepare() (sample rate 0 before the first). Any thread, but only stable while not
        being re-prepared. */
    const juce::dsp::ProcessSpec& getProcessSpec() const noexcept { return processSpec; }

    //==================================================================================================================
    /** The effect's parameters. The set's structure is fixed after construction; values may be set from any thread. */
    ParameterSet& parameters() noexcept { return parameterSet; }

    /** The effect's parameters (read-only view). */
    const ParameterSet& parameters() const noexcept { return parameterSet; }

    //==================================================================================================================
    /** Type of the tree written by getState(). */
    static const juce::Identifier stateType;

    /** Saves the effect as an `Effect` tree with properties `type` (descriptor id) and `version` (descriptor version)
        and a `Parameters` child. Message thread. */
    juce::ValueTree getState() const;

    /** The effect type id stored in a tree written by getState() (empty if there is none). Any thread. */
    static juce::String getTypeId(const juce::ValueTree& state);

    /** Loads a tree written by getState() of the same effect type. State from an older version is passed through
        migrateParameters() first. Fails, changing nothing, if the tree is not an `Effect` tree, belongs to another
        effect type or was written by a newer version. Message thread. */
    juce::Result setState(const juce::ValueTree& state);

protected:
    Effect() = default;

    /** Called by prepare() after the parameters are prepared. Allocate buffers and set up DSP state here. */
    virtual void prepareEffect(const juce::dsp::ProcessSpec& spec) { juce::ignoreUnused(spec); }

    /** Called by reset(): clear any internal DSP state (delay lines, filter memories). */
    virtual void resetEffect() {}

    /** Converts a `Parameters` tree saved by an older version of this effect (`savedVersion` < descriptor version) into
        the current layout. The default returns it unchanged. Message thread. */
    virtual juce::ValueTree migrateParameters(juce::ValueTree savedParameters, int savedVersion) const
    {
        juce::ignoreUnused(savedVersion);
        return savedParameters;
    }

private:
    ParameterSet parameterSet;
    juce::dsp::ProcessSpec processSpec{0.0, 0, 0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Effect)
};

} // namespace gedit::dsp
