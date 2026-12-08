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

#include "DSP/Mastering/Biquad.h"
#include "DSP/Mastering/TruePeakDetector.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace gedit::dsp
{

/** An ITU-R BS.1770-4 / EBU R128 loudness meter (not an Effect: it never changes the audio).

    - K-weighting (the BS.1770 pre-filter and RLB high-pass, designed for any sample rate), channel weights 1.0 for
      L, R and C, 0 for LFE and 1.41 for the surrounds when there are 6 or more channels (5.1 order).
    - Momentary loudness over 400 ms and short-term over 3 s, both updated every 100 ms.
    - Integrated loudness over 400 ms blocks with 75 % overlap, gated at -70 LUFS absolute and -10 LU relative.
    - Loudness range (EBU Tech 3342): the 10th to 95th percentile of the short-term values, gated at -70 LUFS absolute
      and -20 LU relative.
    - True peak: 4x oversampling with the BS.1770 Annex 2 polyphase FIR (TruePeakDetector); also the sample peak.

    Gating uses histograms with 0.01 dB bins, so memory and work per update are fixed however long the programme is.
    Readings below -100 (and "minus infinity", before there is enough audio) are reported as -100.

    Threading: prepare() and reset() on one thread while process() is not running; process() on the audio (or a
    worker) thread, real-time safe; getReading() from any thread (atomics inside). */
class LoudnessMeter
{
public:
    LoudnessMeter();

    /** Allocates for `numChannels` channels at `sampleRate` and resets. `maxBlockSize` is accepted for symmetry with
        effects (any block size works). Not concurrently with process(). */
    void prepare(double sampleRate, int maxBlockSize, int numChannels);

    /** Clears all measurements (integrated, range and peaks start again). Real-time safe. Not concurrently with
        process(). */
    void reset();

    /** Measures the first `numSamples` samples of `block` (channels beyond the prepared count are ignored). Real-time
        safe. */
    void process(const juce::AudioBuffer<float>& block, int numSamples) noexcept;

    /** A snapshot of every measurement. Loudness in LUFS, range in LU, peaks in dBTP / dBFS; -100 stands for minus
        infinity (and the loudness range is 0 until there is a range). */
    struct Reading
    {
        float momentaryLufs = -100.0f, shortTermLufs = -100.0f, integratedLufs = -100.0f, loudnessRange = 0.0f,
              truePeakDb = -100.0f, samplePeakDb = -100.0f;
    };

    /** The latest measurements. Lock-free. Any thread. */
    Reading getReading() const noexcept;

    /** The value reported for silence / not enough audio. */
    static constexpr float minusInfinity = -100.0f;

private:
    void finishHop() noexcept;
    void updateGatedMeasurements() noexcept;

    struct Channel
    {
        BiquadState preFilter, highPass;
        TruePeakDetector truePeak;
        double weight = 1.0;
        float samplePeak = 0.0f, interSamplePeak = 0.0f;
    };

    /** Energies and counts of gated blocks in 0.01 dB bins from -70 to +10 LUFS. */
    struct Histogram
    {
        std::vector<double> energy;
        std::vector<std::int64_t> count;
        std::int64_t total = 0;
        double totalEnergy = 0.0;

        void allocate();
        void clear() noexcept;
        void add(double blockEnergy, double lufs) noexcept;
    };

    static constexpr int shortTermHops = 30; // 3 s of 100 ms hops
    static constexpr int momentaryHops = 4;  // 400 ms

    double currentSampleRate = 48000.0;
    BiquadCoefficients preFilterCoefficients, highPassCoefficients;
    std::vector<Channel> channels;
    int hopLength = 4800;
    int hopPosition = 0;
    double hopEnergy = 0.0;
    std::array<double, shortTermHops> hops{};
    int hopsWritten = 0;
    Histogram blocks, shortTerms;

    std::atomic<float> momentary{minusInfinity}, shortTerm{minusInfinity}, integrated{minusInfinity}, range{0.0f},
        truePeak{minusInfinity}, samplePeak{minusInfinity};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LoudnessMeter)
};

} // namespace gedit::dsp
