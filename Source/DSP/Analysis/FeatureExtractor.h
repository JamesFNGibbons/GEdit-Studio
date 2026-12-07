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

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <vector>

namespace gedit::dsp::analysis
{

/** Receives analysis progress, 0..1, on the thread doing the analysis. It is called often (every few ms of work), so
    it must be cheap. */
using ProgressCallback = std::function<void(float)>;

/** Compact features of a whole track, computed in one streaming pass by FeatureExtractor and shared by the tempo,
    beat and key detectors. Its size grows with the track's length but not with its sample rate: about 16 MB per hour
    of audio. Plain data: safe to move between threads, not to share while being written. */
struct AnalysisFeatures
{
    /** Sample rate of the original audio. */
    double sourceSampleRate = 0.0;

    /** Rate the downmixed, decimated signal was analysed at (around 11-16 kHz). */
    double analysisSampleRate = 0.0;

    /** Length of the original audio in seconds. */
    double durationSeconds = 0.0;

    /** Samples (at analysisSampleRate) per fine envelope block. */
    int blockSize = 32;

    /** Fine envelope blocks per second. Block j covers [j, j + 1) / blockRate seconds. */
    double blockRate = 0.0;

    /** Mean-square level of each block, full band. */
    std::vector<float> blockEnergy;

    /** Mean-square level of each block below about 150 Hz (kick and bass). */
    std::vector<float> lowBandEnergy;

    /** Attack strength per block: the rise in short-term RMS level (a sharp, well-timed onset function). */
    std::vector<float> attack;

    /** Spectral flux (half-wave rectified change of log magnitude) per STFT frame. Robust onset strength used for
        tempo estimation. */
    std::vector<float> spectralFlux;

    /** Spectral flux frames per second. */
    double fluxFrameRate = 0.0;

    /** Pitch-class energy summed over the track (index 0 = C, 9 = A; A4 = 440 Hz). */
    std::array<double, 12> chroma{};

    /** Number of STFT frames that contributed to `chroma`. */
    int chromaFrames = 0;

    /** Robust peak block energy (99th percentile), used as the reference for "audible". */
    float referenceEnergy = 0.0f;

    /** Time of the first audible block (level within 30 dB of referenceEnergy), in seconds. */
    double audibleStartSeconds = 0.0;

    /** True when the audio is effectively silent (below about -90 dBFS throughout). */
    bool isSilent = true;

    /** Seconds at the start of fine envelope block `index`. */
    double blockTime(double index) const noexcept { return index / blockRate; }
};

/** Turns a decoded track into AnalysisFeatures: downmixes to mono, low-passes and decimates to about 11 kHz, then
    computes fine level/attack envelopes, a spectral-flux onset envelope and a chroma profile in a single streaming
    pass. Memory use beyond the (caller-owned) input stays small and independent of the sample rate.

    Stateless apart from its options; one instance may be used from several threads at once. Any thread except the
    audio thread: this does heavy work and allocates. */
class FeatureExtractor
{
public:
    /** Settings for FeatureExtractor. */
    struct Options
    {
        /** The signal is decimated by the largest integer factor that keeps it at or above this rate. */
        double targetSampleRate = 11025.0;

        /** `progress` is reported from 0 up to this value, so callers can reserve the rest for later stages. */
        float progressScale = 1.0f;
    };

    FeatureExtractor() = default;
    explicit FeatureExtractor(Options optionsToUse) : options(optionsToUse) {}

    /** Extracts features from all channels of `audio` (downmixed). Returns nothing if the input is empty or invalid,
        or if `shouldCancel` becomes true. `onProgress` (optional) is called with values rising from 0 to
        Options::progressScale as the audio is consumed.
        Any thread except the audio thread. */
    std::optional<AnalysisFeatures> extract(const juce::AudioBuffer<float>& audio, double sampleRate,
                                            const std::atomic<bool>* shouldCancel = nullptr,
                                            const ProgressCallback& onProgress = {}) const;

private:
    Options options;
};

} // namespace gedit::dsp::analysis
