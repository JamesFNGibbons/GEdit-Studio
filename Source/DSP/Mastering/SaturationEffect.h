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

#include "DSP/Framework/Effect.h"

#include <juce_dsp/juce_dsp.h>

#include <memory>
#include <vector>

namespace gedit::dsp
{

/** Oversampled waveshaping saturation for mastering.

    Parameters:
    - "drive": 0 to 36 dB, default 6 dB. Gain into the shaper (smoothed).
    - "type": 0 Tape (tanh, odd harmonics), 1 Tube (biased tanh, adds even harmonics), 2 Soft Clip (cubic,
      clean until it clips at full scale), default Tape. All three have unity gain for small signals.
    - "mix": 0 to 100 %, default 100 % (the dry path is delayed to match, so blends are phase-coherent).
    - "output": -24 to +24 dB, default 0 dB, after the mix.
    - "oversampling": 0 = 2x, 1 = 4x, default 4x. Linear-phase FIR half-band filters (juce::dsp::Oversampling).

    The latency (getLatencySamples) is the same for 2x and 4x: the shorter path is padded with a delay, so switching
    the oversampling never changes the reported latency. A 5 Hz DC blocker removes the offset the Tube curve creates.
    While bypassed the dry signal is still delayed by the latency. */
class SaturationEffect final : public Effect
{
public:
    /** Values of the "type" parameter. */
    enum class Type
    {
        tape = 0,
        tube,
        softClip
    };

    /** Builds the parameters. Message thread. */
    SaturationEffect();
    ~SaturationEffect() override;

    /** id "gedit.saturation", category "Mastering", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Saturates the block in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

    /** The oversampling filters' delay at the prepared rate (0 before prepare()). Any thread after prepare(). */
    int getLatencySamples() const noexcept override { return latency; }

    /** The transfer curve of `curve` (no drive, no DC blocker). Stateless, real-time safe. Any thread. */
    static float shape(Type curve, float x) noexcept;

private:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override;
    void resetEffect() override;

    Parameter& drive;
    Parameter& type;
    Parameter& mix;
    Parameter& output;
    Parameter& oversampling;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler2x, oversampler4x;
    int latency = 0;
    int padding2x = 0, padding4x = 0;
    int activeOversampling = -1;

    juce::AudioBuffer<float> dryDelay, dryScratch, paddingDelay;
    int dryWritePosition = 0, paddingWritePosition = 0;
    std::vector<float> driveGains;
    std::vector<double> dcInput, dcOutput;
    double dcCoefficient = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SaturationEffect)
};

} // namespace gedit::dsp
