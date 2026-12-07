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

#include "DSP/Analysis/BandSplitter.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>
#include <vector>

namespace gedit::dsp::analysis
{

/** A frequency-coloured waveform summary: for each short, fixed-length stretch of audio (a bin),
    its peak level and how much energy it has in the low, mid and high bands. Drawn as a Serato-style
    overview, where the height comes from the peak and the colour from the bands.

    Produced by BandWaveformAnalyser. A plain value; once built it is normally shared immutably
    (std::shared_ptr<const BandWaveform>), so every method is const and safe on any thread. */
struct BandWaveform
{
    /** One stretch of audio. */
    struct Bin
    {
        float peak = 0.0f;                         ///< largest |sample| on either channel
        float low = 0.0f, mid = 0.0f, high = 0.0f; ///< mean square of each band of the mono mix

        /** RMS level of the mono mix, from the band energies (the bands split the spectrum, so
            their energies add up to about the whole signal's). Any thread. */
        float getRms() const noexcept { return std::sqrt(juce::jmax(0.0f, low + mid + high)); }
    };

    /** How band energies become colour weights. The weights compensate for music's falling
        spectrum (a mix has far more energy in the bass than in the hats), so each band can win its
        own columns; `contrast` > 1 makes the dominant band more dominant (purer colours). */
    struct ColourMapping
    {
        float lowWeight = 1.0f, midWeight = 1.0f, highWeight = 1.0f;
        float contrast = 1.0f;
    };

    /** Length of one bin in seconds (a whole number of samples at the analysed rate). */
    double binSeconds = 0.0;
    std::vector<Bin> bins;

    /** Seconds covered by all the bins. Any thread. */
    double getLengthSeconds() const noexcept { return binSeconds * static_cast<double>(bins.size()); }

    /** The largest bin peak (0 when empty). Any thread. */
    float getPeak() const noexcept;

    /** The bins overlapping [startSeconds, endSeconds) merged into one: the largest peak and the
        mean of each band's energy. At least the bin containing startSeconds is used, so a range
        shorter than a bin still returns that bin. Outside the waveform: an empty (silent) bin.
        Any thread. */
    Bin summarise(double startSeconds, double endSeconds) const noexcept;

    /** Additive colour mix for a bin: {red (low), green (mid), blue (high)}, each 0..1. Each band's
        RMS is scaled by its weight and divided by the largest, so the dominant band is 1, then
        raised to `contrast`. Silence gives all zeros. Any thread. */
    static std::array<float, 3> colourMix(const Bin& bin, const ColourMapping& mapping) noexcept;
};

/** Builds a BandWaveform from stereo audio fed in pieces of any size: splits the mono mix into bands
    with BandSplitter and accumulates peak and band energies per bin.

    Every bin shows the sound that is in it: each band is shifted back by its filters' group delay
    (BandSplitter::getGroupDelays, about 2.4 ms for the low band) and the peak by none, so a kick's
    peak and its red low-band energy start in the same bin as the kick itself, wherever it falls.
    finish() runs the filters on past the end of the input so the last bins get their energy too.

    Owned by whoever is analysing (e.g. engine::OverviewRenderJob); use from one thread at a time.
    process() appends to a vector (reserve it with prepare's expectedSamples), so it is not for the
    audio thread. */
class BandWaveformAnalyser
{
public:
    /** Starts a new waveform. `binSeconds` is rounded to a whole number of samples (at least one).
        `expectedSamples`, if known, reserves room for every bin up front. Any thread. */
    void prepare(double sampleRate, double binSeconds, juce::int64 expectedSamples = 0);

    /** Analyses `numSamples` more samples. `right` may be null for mono. Any thread. */
    void process(const float* left, const float* right, int numSamples);

    /** Flushes a partly filled last bin and returns the waveform; the analyser is then empty until
        prepared again. Any thread. */
    BandWaveform finish();

    /** The bins finished so far, with binSeconds set: a waveform that grows as input is processed,
        for showing an analysis while it runs. It lags the input by up to getAlignmentDelay() samples
        plus a bin; finish() completes it. Same thread as process(). */
    const BandWaveform& getBinsSoFar() const noexcept { return result; }

    /** Samples per bin after rounding (valid after prepare). Any thread. */
    int getSamplesPerBin() const noexcept { return samplesPerBin; }

    /** How many samples the analysis runs behind its input to line the bands up (the longest band
        delay, rounded); valid after prepare. Any thread. */
    int getAlignmentDelay() const noexcept { return alignment; }

private:
    /** A fixed delay of a whole number of samples (0 passes straight through). */
    struct Delay
    {
        std::vector<float> samples;
        size_t position = 0;

        void setLength(int length)
        {
            samples.assign(static_cast<size_t>(juce::jmax(0, length)), 0.0f);
            position = 0;
        }
        float process(float x) noexcept
        {
            if (samples.empty())
                return x;
            const auto out = samples[position];
            samples[position] = x;
            position = (position + 1) % samples.size();
            return out;
        }
    };

    /** Analyses one sample: `peak` is the input's |level|, the bands come from the splitter. */
    void processSample(float peak, float mono);
    void flushBin();

    BandSplitter splitter;
    BandWaveform result;
    int samplesPerBin = 1;
    int samplesInBin = 0;
    float binPeak = 0.0f;
    double sumLow = 0.0, sumMid = 0.0, sumHigh = 0.0;

    // Everything is delayed to match the latest band, then the first `alignment` samples (which
    // belong before the input started) are dropped and the same number of trailing ones added.
    int alignment = 0;
    int toSkip = 0;
    Delay peakDelay, lowDelay, midDelay, highDelay;
};

} // namespace gedit::dsp::analysis
