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
#include "DSP/Mastering/Dynamics.h"
#include "DSP/Mastering/LinkwitzRiley.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <vector>

namespace gedit::dsp
{

/** Three-band mastering compressor. The signal is split by two 4th-order Linkwitz-Riley crossovers (the low band is
    passed through the upper crossover's all-pass), so with no compression the bands sum back with a flat magnitude.
    Each band has its own peak compressor, stereo-linked, with the soft-knee curve of CompressorEffect.

    Parameters:
    - "xover_low": 20 Hz to 2 kHz, default 120 Hz. "xover_high": 200 Hz to 16 kHz, default 2.5 kHz. The upper
      crossover is kept at least a third of an octave above the lower one.
    - Per band, with prefix "low_", "mid_" and "high_":
      - "<band>threshold": -60 to 0 dB, default -18 dB
      - "<band>ratio": 1:1 to 20:1, default 2.5:1
      - "<band>attack": 0.05 to 250 ms, defaults 20 / 10 / 5 ms
      - "<band>release": 5 to 2500 ms, defaults 200 / 150 / 100 ms
      - "<band>makeup": -12 to +24 dB, default 0 dB
      - "<band>solo": Off/On. When any band is soloed only soloed bands are heard.
      - "<band>bypass": Off/On. The band passes uncompressed (no makeup either).
    - "knee": 0 to 24 dB, default 6 dB (all bands).
    - "output": -24 to +24 dB, default 0 dB.

    Crossover frequencies are smoothed and the filters updated every 32 samples on a running count; solo and bypass
    fade over 5 ms. No latency. */
class MultibandCompressorEffect final : public Effect
{
public:
    /** Number of bands. */
    static constexpr int numBands = 3;

    /** Builds the parameters. Message thread. */
    MultibandCompressorEffect();

    /** id "gedit.multiband", category "Mastering", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Compresses the block in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

    /** Deepest gain reduction of band `band` (0 low, 1 mid, 2 high) during the last block, in dB as a positive number
        (0 = none). Lock-free. Any thread. */
    float getGainReductionDb(int band) const noexcept;

    /** The deepest gain reduction of the three bands, in dB as a positive number. Lock-free. Any thread. */
    float getGainReductionDb() const noexcept override
    {
        return std::max({getGainReductionDb(0), getGainReductionDb(1), getGainReductionDb(2)});
    }

    /** The parameter-id prefix of band `band`: "low_", "mid_" or "high_". Any thread. */
    static const char* bandPrefix(int band) noexcept;

private:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override;
    void resetEffect() override;
    void updateCrossovers(bool snap) noexcept;

    struct BandParameters
    {
        Parameter& threshold;
        Parameter& ratio;
        Parameter& attack;
        Parameter& release;
        Parameter& makeup;
        Parameter& solo;
        Parameter& bypass;
    };

    struct BandState
    {
        dynamics::GainEnvelope envelope;
        double audible = 1.0;  // solo/mute fade, 0 .. 1
        double bypassed = 0.0; // bypass fade, 0 .. 1
    };

    struct ChannelState
    {
        LinkwitzRiley4State lowSplit, highSplit;
    };

    Parameter& lowCrossover;
    Parameter& highCrossover;
    std::vector<BandParameters> bands;
    Parameter& knee;
    Parameter& output;

    std::array<BandState, numBands> bandStates;
    std::vector<ChannelState> channels;
    std::vector<std::array<double, numBands>> bandSignals; // per channel, one sample
    LinkwitzRiley4 lowFilters, highFilters;
    int samplesUntilUpdate = 0;
    double fadeCoefficient = 0.0;

    std::array<std::atomic<float>, numBands> gainReductionDb{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultibandCompressorEffect)
};

} // namespace gedit::dsp
