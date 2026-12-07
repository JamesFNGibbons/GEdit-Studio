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

#include <juce_dsp/juce_dsp.h>

namespace gedit::dsp::effects
{

/** Utility gain and pan: the reference effect for the framework.

    Parameters:
    - "gain": -60 to +24 dB, default 0 dB. The bottom of the range is silence ("-inf dB"). Smoothed linearly in dB, so
      ramps sound even (multiplicative in linear gain) and never zipper.
    - "pan": -1 (left) to +1 (right), default 0. For stereo input it is a constant-power balance
      (dsp::constantPowerBalance): the centre is unity on both sides and the far side fades along the sine law.
      Mono input ignores pan. Channels beyond the first two get gain only.

    At 0 dB and centre pan the output is bit-identical to the input. Threading as for every Effect. */
class GainEffect final : public Effect
{
public:
    /** Builds the parameters. Message thread. */
    GainEffect();

    /** id "gedit.gain", category "Utility", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Applies gain and pan in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

    /** Lowest gain in dB; at or below it the effect outputs silence. */
    static constexpr float minimumGainDb = -60.0f;

    /** Highest gain in dB. */
    static constexpr float maximumGainDb = 24.0f;

private:
    Parameter& gain;
    Parameter& pan;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GainEffect)
};

} // namespace gedit::dsp::effects
