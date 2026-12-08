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

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <functional>

namespace gedit::dsp
{

/** Offline analysis of a finished mix or master: loudness (via LoudnessMeter), peaks, dynamics, tonal balance and
    stereo image, for mastering suggestions and the report view. Deterministic. Allocates freely: call it on a worker
    thread (a core::Job), never on the audio thread. */
class MasteringAnalysis
{
public:
    /** Number of 1/3-octave bands in Report::spectrumDb (ISO centres 20 Hz to 20 kHz). */
    static constexpr int numSpectrumBands = 31;

    /** Everything analyse() measures. -100 stands for minus infinity. */
    struct Report
    {
        /** False if keepGoing() cancelled the analysis (the other fields are then incomplete). */
        bool completed = false;

        /** Length analysed, in seconds. */
        double durationSeconds = 0.0;

        /** BS.1770-4 integrated loudness (LUFS) and EBU Tech 3342 loudness range (LU). */
        float integratedLufs = -100.0f, loudnessRange = 0.0f;

        /** Loudest momentary (400 ms) and short-term (3 s) loudness (LUFS). */
        float maxMomentaryLufs = -100.0f, maxShortTermLufs = -100.0f;

        /** 4x true peak (dBTP) and sample peak (dBFS), over all channels. */
        float truePeakDb = -100.0f, samplePeakDb = -100.0f;

        /** RMS of all samples of all channels (dBFS), and the crest factor: sample peak minus RMS (dB). */
        float rmsDb = -100.0f, crestFactorDb = 0.0f;

        /** Peak-to-loudness ratio, true peak minus integrated loudness (dB): an estimate of the dynamic range left
            (EBU R128 PLR; heavily limited masters sit around 8 dB, dynamic ones 14 dB and more). 0 for silence. */
        float plrDb = 0.0f;

        /** Average power in each 1/3-octave band (dB, so a full-scale sine reads -3 dB in its band), from Hann-windowed
            16384-point FFTs of the channel average. Bands above Nyquist read -100. */
        std::array<float, numSpectrumBands> spectrumDb{};

        /** Pearson correlation of left and right (+1 mono, 0 unrelated, -1 out of phase). 1 for mono input. */
        float correlation = 1.0f;

        /** Side energy as a share of mid plus side energy: 0 mono, 0.5 uncorrelated, 1 fully out of phase. */
        float width = 0.0f;

        /** Correlation of left and right below 150 Hz (LR4 low-pass): below about 0.5 the bass may vanish in mono. */
        float lowEndCorrelation = 1.0f;

        /** Number of clipped runs: 3 or more consecutive samples at or above 0.999 of full scale (-0.009 dBFS), or any
            sample beyond full scale, counted once per run per channel. */
        int clipCount = 0;
    };

    /** The centre frequency of 1/3-octave band `band` (0 = 20 Hz ... 17 = 1 kHz ... 30 = 20 kHz; exact base-2
        centres 1000 * 2^((band - 17) / 3)). Any thread. */
    static double spectrumBandCentre(int band) noexcept;

    /** Analyses `audio` at `sampleRate`. `keepGoing` (may be empty) is called now and then with the progress (0 to 1)
        and cancels the analysis by returning false. Any thread except the audio thread. */
    static Report analyse(const juce::AudioBuffer<float>& audio, double sampleRate,
                          std::function<bool(float progress)> keepGoing);
};

} // namespace gedit::dsp
