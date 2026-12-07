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

    /** process() block by block, for audio too long to hold in memory (stem separation streams whole
        tracks through it). The input arrives in pieces of any size through push(); each call writes
        every output sample whose taps are all available by then, and finish() writes the rest. The
        output, concatenated, is bit-identical to process() on the whole input: the same taps are
        summed in the same order, and samples beyond either end of the input count as silence.

        Memory: the input not yet consumed (about 2 x getHalfLength() samples per channel plus the
        largest block pushed) and the caller's output buffer.

        Worker thread; one stream per run. The SincResampler must outlive it. */
    class Stream
    {
    public:
        /** A run over `inputLength` samples (in total) of `numChannels` channels. */
        Stream(const SincResampler& resampler, int numChannels, int inputLength);

        /** False if the resampler's rates are invalid, the length is out of range or there are no
            channels; push() and finish() then write nothing. */
        bool isValid() const noexcept { return outputLength >= 0 && numChannels > 0; }

        /** Output samples the whole run makes: SincResampler::getOutputLength(inputLength). */
        int getOutputLength() const noexcept { return outputLength; }

        /** Output samples written so far. */
        int getNumOutputsWritten() const noexcept { return static_cast<int>(nextOutput); }

        /** Takes `numSamples` samples of `input` (its first numChannels channels) from `startSample`
            and writes the output samples now complete to `output` from sample 0, growing it if it is
            too small (it is never shrunk, so a reused buffer stops allocating). Input past
            inputLength in total is ignored. Returns how many output samples were written. */
        int push(const juce::AudioBuffer<float>& input, int startSample, int numSamples,
                 juce::AudioBuffer<float>& output);

        /** Ends the input (anything not pushed counts as silence) and writes every remaining output
            sample to `output` as push() does. Returns how many were written. */
        int finish(juce::AudioBuffer<float>& output);

    private:
        int produce(juce::AudioBuffer<float>& output);

        const SincResampler& resampler;
        int numChannels = 0;
        std::int64_t inputLength = 0;
        int outputLength = -1;
        bool finished = false;

        juce::AudioBuffer<float> history; // input samples [historyStart, historyStart + historyCount)
        std::int64_t historyStart = 0;
        int historyCount = 0;
        std::int64_t nextOutput = 0;
        std::vector<double> coefficients;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Stream)
    };

private:
    double inRate, outRate;
    bool valid = false, exact = false;
    std::int64_t upFactor = 1, downFactor = 1; // out/in = upFactor/downFactor when exact
    int halfLength = 1;                        // taps per side, in input samples
    int numPhases = 1;
    std::vector<double> table; // numPhases (+1 when interpolated) rows of 2 * halfLength taps

    double kernel(double t, double cutoff, double beta) const;

    /** The taps for output sample `n`: sets `base` (tap 0 reads input sample base - halfLength + 1)
        and returns a row of 2 * halfLength coefficients, either in `table` or interpolated into
        `coefficients` (which must hold 2 * halfLength values). */
    const double* tapsFor(std::int64_t n, std::int64_t& base, std::vector<double>& coefficients) const noexcept;
};

} // namespace gedit::dsp
