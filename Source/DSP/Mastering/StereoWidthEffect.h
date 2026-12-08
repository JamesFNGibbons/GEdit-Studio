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
#include "DSP/Mastering/LinkwitzRiley.h"

#include <juce_dsp/juce_dsp.h>

namespace gedit::dsp
{

/** Mid/side stereo width for mastering. Works on the first two channels (mono input passes through untouched).

    Parameters:
    - "width": 0 to 200 %, default 100 %. Scales the side signal: 0 % is mono, 200 % doubles the side.
    - "bass_mono": 0 to 500 Hz, below 10 Hz = Off (default). Removes the side signal below the frequency with a
      24 dB/oct Linkwitz-Riley high-pass, so the low end is mono. Switching it fades in and out over 20 ms.
    - "balance": -100 to +100 %, default 0. Mid/side balance on a constant-power law: negative turns the side down
      (towards mid only at -100), positive turns the mid down (side only at +100); 0 leaves both at unity.

    At the defaults the output is bit-identical to the input. Width and balance are smoothed per sample. No latency. */
class StereoWidthEffect final : public Effect
{
public:
    /** Builds the parameters. Message thread. */
    StereoWidthEffect();

    /** id "gedit.width", category "Mastering", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Processes the block in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

private:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override;
    void resetEffect() override;

    Parameter& width;
    Parameter& bassMono;
    Parameter& balance;

    LinkwitzRiley4 sideFilter;
    LinkwitzRiley4State sideFilterState;
    float sideFilterFrequency = -1.0f;
    double bassMonoAmount = 0.0; // 0 .. 1, faded
    double fadeCoefficient = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StereoWidthEffect)
};

} // namespace gedit::dsp
