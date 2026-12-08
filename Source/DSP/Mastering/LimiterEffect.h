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

#include <atomic>
#include <vector>

namespace gedit::dsp
{

/** True-peak lookahead brickwall limiter for the end of the mastering chain.

    Parameters:
    - "ceiling": -12 to 0 dBTP, default -1.0 dBTP. The output's true peak (BS.1770 4x) never exceeds it.
    - "gain": 0 to +24 dB, default 0 dB. Drive into the limiter.
    - "release": 1 to 1000 ms, default 100 ms (ignored while "auto_release" is on).
    - "auto_release": Off/On, default On. Program-dependent release between 15 ms (isolated peaks) and 300 ms
      (dense limiting), so transients recover fast without pumping on sustained material.
    - "lookahead": 1 to 5 ms, default 2 ms. Changing it changes the latency and re-primes the limiter (a short gap).
    - "link": 0 to 100 %, default 100 %. How far each channel's gain follows the channel needing most reduction.

    How it holds the ceiling: every input sample's interval to the next is measured with the BS.1770 4x interpolator
    (TruePeakDetector), giving the gain that interval may have. That requirement is held for the lookahead plus 14
    samples (a sliding minimum), released (instantly down, smoothly up), then smoothed by two cascaded moving averages
    whose combined length is the lookahead. Because every average only mixes values that are already low enough for
    the sample they will be applied to, the gain is guaranteed to be at or below each sample's requirement for 7
    samples either side of it, which covers the interpolator's span, and the attack is a smooth S-curve with no
    distortion of the transient. The internal target sits 0.05 dB under the ceiling, and a final sample clamp at the
    ceiling is a safety net that should never engage.

    Latency: lookahead + 12 samples. Kept while bypassed. Everything runs per sample, so the output does not depend
    on the block size. */
class LimiterEffect final : public Effect
{
public:
    /** Builds the parameters. Message thread. */
    LimiterEffect();
    ~LimiterEffect() override;

    /** id "gedit.limiter", category "Mastering", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Limits the block in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

    /** Lookahead plus the true-peak detector's alignment, in samples. Any thread. */
    int getLatencySamples() const noexcept override { return latencySamples.load(std::memory_order_relaxed); }

    /** The deepest gain reduction during the last processed block, in dB as a positive number (0 = none). Lock-free.
        Any thread. */
    float getGainReductionDb() const noexcept override { return gainReductionDb.load(std::memory_order_relaxed); }

    /** Longest lookahead in milliseconds. */
    static constexpr float maximumLookaheadMs = 5.0f;

    /** Samples of hold either side of each peak's requirement (covers the 12-tap interpolator). */
    static constexpr int holdMargin = 7;

private:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override;
    void resetEffect() override;
    int lookaheadSamplesFor(double sampleRate) const noexcept;
    void configure(int newLookaheadSamples) noexcept;

    struct Channel;

    Parameter& ceiling;
    Parameter& gain;
    Parameter& release;
    Parameter& autoRelease;
    Parameter& lookahead;
    Parameter& link;

    std::vector<Channel> channels;
    std::vector<double> requirements; // per channel, one sample
    juce::AudioBuffer<float> delayLine;
    int delayWritePosition = 0;
    int lookaheadSamples = 0;
    int maximumLookaheadSamples = 0;
    double averageCoefficient = 0.0;

    std::atomic<int> latencySamples{0};
    std::atomic<float> gainReductionDb{0.0f};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LimiterEffect)
};

} // namespace gedit::dsp
