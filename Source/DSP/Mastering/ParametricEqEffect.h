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

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <vector>

namespace gedit::dsp
{

/** Eight-band parametric mastering EQ (minimum phase, RBJ biquads in double precision).

    Parameters (n = 1 .. 8):
    - "band<n>_enabled": Off/On, default Off.
    - "band<n>_type": 0 Bell, 1 Low Shelf, 2 High Shelf, 3 Low Cut, 4 High Cut, 5 Notch. Defaults: band 1 Low Cut,
      band 2 Low Shelf, bands 3-6 Bell, band 7 High Shelf, band 8 High Cut.
    - "band<n>_freq": 10 Hz to 22 kHz, defaults 30, 100, 250, 600, 1500, 3500, 8000, 18000 Hz.
    - "band<n>_gain": -30 to +30 dB, default 0 (bells and shelves only).
    - "band<n>_q": 0.1 to 18, default 0.707. For shelves it sets the shelf's slope; for cuts the resonance (0.707 is
      Butterworth, -3 dB at the frequency, at every slope).
    - "band<n>_slope": 0 = 12, 1 = 24, 2 = 48 dB/oct, default 24 (cuts only; cascaded Butterworth sections).
    - "band<n>_mode": 0 Stereo, 1 Mid, 2 Side, default Stereo. Mid and Side filter only the M or S signal of the first
      two channels (mono input: Mid filters the channel, Side does nothing).
    - "output": -24 to +24 dB, default 0.

    Frequency, gain and Q are smoothed; the filter coefficients are recomputed every 16 samples from the smoothed values
    and interpolated linearly per sample in between, so sweeps are free of zipper noise. Switching a band on or off, its
    type or its slope also glides the coefficients over 16 samples. Coefficient updates are aligned to a running sample
    count, not to block boundaries, so the output does not depend on the block size. No latency. */
class ParametricEqEffect final : public Effect
{
public:
    /** Number of bands. */
    static constexpr int numBands = 8;

    /** Values of the "band<n>_type" parameters. */
    enum class BandType
    {
        bell = 0,
        lowShelf,
        highShelf,
        lowCut,
        highCut,
        notch
    };

    /** Values of the "band<n>_mode" parameters. */
    enum class StereoMode
    {
        stereo = 0,
        mid,
        side
    };

    /** Most biquad sections one band uses (a 48 dB/oct cut). */
    static constexpr int maxStages = 4;

    /** Builds the parameters. Message thread. */
    ParametricEqEffect();

    /** id "gedit.eq", category "Mastering", version 1. Any thread. */
    static const EffectDescriptor& descriptor();

    /** Returns descriptor(). Any thread. */
    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    /** Filters the block in place. Real-time safe. Audio thread. */
    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override;

    /** The id of band `band` (0-based) parameter `name` ("enabled", "type", "freq", "gain", "q", "slope", "mode"),
        e.g. bandParameterId(0, "freq") == "band1_freq". Any thread. */
    static juce::String bandParameterId(int band, const juce::String& name);

    /** The sections band `band` (0-based) uses for the given settings, unused ones set to identity. Disabled bands are
        all identity. Real-time safe. Any thread. */
    static std::array<BiquadCoefficients, maxStages> designBand(double sampleRate, BandType type, double frequency,
                                                                double gainDb, double q, int slopeIndex,
                                                                bool enabled) noexcept;

    /** The response in dB at `frequency` of one band (0-based), from its current parameter targets, for drawing the
        curve. Uses the prepared sample rate (48 kHz before prepare()). Any thread. */
    float getBandResponseDb(int band, double frequency) const noexcept;

    /** The response in dB at `frequency` of all enabled bands plus the output gain (Stereo/Mid/Side ignored). Any
        thread. */
    float getResponseDb(double frequency) const noexcept;

private:
    void prepareEffect(const juce::dsp::ProcessSpec& spec) override;
    void resetEffect() override;

    struct BandParameters
    {
        Parameter& enabled;
        Parameter& type;
        Parameter& frequency;
        Parameter& gain;
        Parameter& q;
        Parameter& slope;
        Parameter& mode;
    };

    struct BandState
    {
        std::array<BiquadCoefficients, maxStages> from{}, to{};
        std::vector<std::array<BiquadState, maxStages>> channels; // one per prepared channel
        int activeStages = 0;
        bool moving = false;
        bool enabled = false;
        int type = 0, slope = 0, mode = 0;
    };

    std::array<BiquadCoefficients, maxStages> designFromTargets(const BandParameters& band,
                                                                double sampleRate) const noexcept;
    void snapBands() noexcept;
    void updateCoefficients() noexcept;
    static int countActiveStages(const BandState& state) noexcept;
    void processRun(juce::dsp::AudioBlock<float>& block, size_t start, int length, size_t numChannels) noexcept;

    static constexpr int chunkSize = 16;

    std::vector<BandParameters> bands;
    Parameter& output;

    std::array<BandState, numBands> states;
    std::vector<double> frame; // one sample of every channel while it passes through the bands
    int samplesUntilUpdate = 0;
    int chunkPosition = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParametricEqEffect)
};

} // namespace gedit::dsp
