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
#include "DSP/Mastering/Biquad.h"
#include "DSP/Mastering/Dynamics.h"

#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <vector>

namespace gedit::dsp
{

/** Mastering bus compressor: feed-forward, soft knee, smooth decoupled attack/release in the log domain (dynamics::GainEnvelope), optional lookahead,
    stereo link, side-chain high-pass and parallel mix.

    Parameters:
    - "threshold": -60 to 0 dB, default -18 dB.
    - "ratio": 1:1 to 20:1, default 4:1.
    - "knee": 0 to 24 dB (width, centred on the threshold), default 6 dB.
    - "attack": 0.05 to 250 ms, default 10 ms.
    - "release": 5 to 2500 ms, default 150 ms.
    - "auto_release": Off/On, default Off. Program-dependent release between 40 ms (short peaks) and 1 s (sustained
      reduction); the release control is ignored while it is on.
    - "makeup": -12 to +24 dB, default 0 dB.
    - "auto_makeup": Off/On, default Off. Adds half the reduction the curve applies at 0 dBFS, on top of "makeup".
    - "mix": 0 to 100 %, default 100 % (parallel compression below 100 %; dry and wet are time-aligned).
    - "lookahead": 0 to 10 ms, default 0. Delays the audio so the detector sees peaks early; reported as latency.
    - "link": 0 to 100 %, default 100 %. How far each channel's detector follows the loudest channel.
    - "detector": 0 Peak, 1 RMS (10 ms), default Peak.
    - "sc_hpf": side-chain high-pass, 0 to 500 Hz (12 dB/oct), below 20 Hz = Off (default), so heavy bass does not
      drive the compression.

    Threshold, ratio, knee, makeup and mix are smoothed per sample; times, switches and the filter are read once per
    block. Every calculation runs per sample, so the output does not depend on the block size. */
class CompressorEffect final : public Effect
{
public:
    /** Builds the parameters. Message thread. */
    CompressorEffect();

    /** id "gedit.compressor", category "Mastering", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Compresses the block in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

    /** The lookahead in samples (0 when it is off). Any thread. */
    int getLatencySamples() const noexcept override { return latencySamples.load(std::memory_order_relaxed); }

    /** The deepest gain reduction during the last processed block, in dB as a positive number (0 = none), for
        metering. Lock-free. Any thread. */
    float getGainReductionDb() const noexcept override { return gainReductionDb.load(std::memory_order_relaxed); }

    /** Longest lookahead in milliseconds. */
    static constexpr float maximumLookaheadMs = 10.0f;

private:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override;
    void resetEffect() override;
    int lookaheadSamples() const noexcept;

    struct Channel
    {
        BiquadState sideChainFilter;
        double meanSquare = 0.0;
        dynamics::GainEnvelope envelope;
        double level = 0.0;
        dynamics::AutoRelease releaseState;
    };

    Parameter& threshold;
    Parameter& ratio;
    Parameter& knee;
    Parameter& attack;
    Parameter& release;
    Parameter& autoRelease;
    Parameter& makeup;
    Parameter& autoMakeup;
    Parameter& mix;
    Parameter& lookahead;
    Parameter& link;
    Parameter& detector;
    Parameter& sideChainFrequency;

    std::vector<Channel> channels;
    juce::AudioBuffer<float> delayLine;
    int delayWritePosition = 0;
    BiquadCoefficients sideChainCoefficients;
    float sideChainCoefficientsFrequency = -1.0f;
    double rmsCoefficient = 0.0;
    double averageCoefficient = 0.0;

    std::atomic<int> latencySamples{0};
    std::atomic<float> gainReductionDb{0.0f};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CompressorEffect)
};

} // namespace gedit::dsp
