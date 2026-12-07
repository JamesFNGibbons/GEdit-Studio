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

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

namespace gedit::dsp
{

/** A high-quality offline sample-rate converter: a Kaiser-windowed sinc low-pass filter evaluated as
    a polyphase filter bank. It is for audio going in and out of neural models, which run at
    44.1 kHz while user files are often 48, 88.2 or 96 kHz, and for any offline decode where quality
    matters more than speed.

    Design (with the default Settings):
    - The filter's band edges are set by the lower of the two rates: flat up to passbandEdge x its
      Nyquist (20 kHz when either rate is 44.1 kHz), fully attenuated from its Nyquist up. So nothing
      above the output's Nyquist aliases when downsampling, and no image appears when upsampling.
    - Kaiser beta and length come from Kaiser's formulas for `stopbandDb` (120 dB) of attenuation
      over that transition band: about 170 taps at 44.1 kHz, proportionally more at a higher input
      rate (about 370 per output sample from 96 kHz).
    - When both rates are whole numbers whose reduced ratio out/in = L/M has L <= maxExactPhases
      (every common audio rate pair: 48k -> 44.1k is 147/160), each output sample uses an exact phase
      of the filter, so there is no interpolation error. Otherwise the filter is tabulated at
      interpolatedPhases phases and interpolated linearly between them.
    - Zero phase: output sample n is centred on input time n * in / out, so source times are kept
      exactly (no latency to compensate). Samples beyond either end of the input count as silence.
    - Computed in double precision; each phase is normalised to unit DC gain.

    Output length is ceil(inputLength * out / in), the same rule as io::detail::getResampledLength.

    Offline only (allocates; tens of millions of multiply-adds per second of audio). Immutable after
    construction, so process() may be called from several worker threads at once; never the audio
    thread. */
class SincResampler
{
public:
    /** Filter design parameters. */
    struct Settings
    {
        /** Top of the flat passband, as a proportion of the lower rate's Nyquist (0.907 = 20 kHz of
            22.05 kHz). */
        double passbandEdge = 0.907;
        /** Stopband attenuation the Kaiser window is designed for, in dB. */
        double stopbandDb = 120.0;
    };

    /** Rational ratios with more phases than this use the interpolated table instead. */
    static constexpr int maxExactPhases = 4096;
    /** Phases in the interpolated table. */
    static constexpr int interpolatedPhases = 4096;

    /** Designs the filter for `inputRate` -> `outputRate` (both > 0). Any thread. */
    SincResampler(double inputRate, double outputRate, Settings settings);

    /** SincResampler with the default Settings. Any thread. */
    SincResampler(double inputRate, double outputRate);

    /** Output length for `inputLength` input samples, or nullopt if a rate isn't positive or the
        result would be too long for an AudioBuffer. Any thread. */
    std::optional<int> getOutputLength(int inputLength) const noexcept;

    /** Half the filter's length, in input samples: how far each output sample reaches either side.
        Any thread. */
    int getHalfLength() const noexcept { return halfLength; }

    /** True if the ratio is handled with exact phases (no coefficient interpolation). Any thread. */
    bool usesExactPhases() const noexcept { return exact; }

    /** Resamples every channel of `input` into `output` (resized to input channels x
        getOutputLength()). `cancel`, if given, is checked every few thousand output samples.
        Returns false (with `output` unspecified) if the rates are invalid, the result is too long
        or `cancel` was set. Worker thread. */
    bool process(const juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& output,
                 const std::atomic<bool>* cancel = nullptr) const;

    /** Constructs a SincResampler with the default settings and runs process(). Worker thread. */
    static bool resample(const juce::AudioBuffer<float>& input, double inputRate, double outputRate,
                         juce::AudioBuffer<float>& output, const std::atomic<bool>* cancel = nullptr);

private:
    double inRate, outRate;
    bool valid = false, exact = false;
    std::int64_t upFactor = 1, downFactor = 1; // out/in = upFactor/downFactor when exact
    int halfLength = 1;                        // taps per side, in input samples
    int numPhases = 1;
    std::vector<double> table; // numPhases (+1 when interpolated) rows of 2 * halfLength taps

    double kernel(double t, double cutoff, double beta) const;
};

} // namespace gedit::dsp
