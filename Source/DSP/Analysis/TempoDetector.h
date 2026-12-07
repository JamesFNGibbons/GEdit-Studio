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

#include <juce_core/juce_core.h>

#include <atomic>
#include <vector>

namespace gedit::dsp::analysis
{

struct AnalysisFeatures;

/** Settings for TempoDetector. */
struct TempoOptions
{
    /** The reported tempo is folded into [minBpm, maxBpm] (by halving or doubling) where possible. */
    double minBpm = 70.0;
    double maxBpm = 180.0;

    /** Between equally strong octave-related tempi, prefer the one closest to this. */
    double preferredBpm = 120.0;

    /** Prefer the faster of two octave-related tempi in range when its pulse is at least this strong, relative to the
        slower one (0..1). Resolves e.g. 87 vs 174 BPM towards 174 when every beat carries a kick. */
    double doubleTempoThreshold = 0.8;

    /** Maximum number of entries in TempoEstimate::candidates. */
    int maxCandidates = 3;
};

/** One tempo hypothesis. */
struct TempoCandidate
{
    double bpm = 0.0;

    /** Relative strength of the periodicity, 0..1 (1 = the strongest found). */
    double score = 0.0;
};

/** Result of TempoDetector::detect. */
struct TempoEstimate
{
    /** Estimated tempo, refined to about 0.01 BPM; 0 if no tempo could be found. */
    double bpm = 0.0;

    /** How strongly periodic the onsets are at `bpm`, 0..1. Below about 0.1 the estimate is unreliable. */
    double confidence = 0.0;

    /** `bpm` first, then half and double tempo (stronger first), then other periodicities found (e.g. 3:2), up to
        TempoOptions::maxCandidates. */
    std::vector<TempoCandidate> candidates;

    bool isValid() const noexcept { return bpm > 0.0; }
};

/** Estimates a track's tempo from its AnalysisFeatures: autocorrelation of the spectral-flux onset envelope scored
    with a comb over beat multiples, octave resolution into the configured BPM range, then refinement against the
    fine attack envelope over the whole track (harmonic Fourier magnitude at the beat frequency), which gives
    sub-0.01 BPM precision on long, steady tracks.

    Stateless apart from its options. Any thread except the audio thread. */
class TempoDetector
{
public:
    TempoDetector() = default;
    explicit TempoDetector(TempoOptions optionsToUse) : options(optionsToUse) {}

    /** Estimates the tempo. Returns an invalid estimate (bpm 0) for silence, very short input or when cancelled.
        Any thread except the audio thread. */
    TempoEstimate detect(const AnalysisFeatures& features, const std::atomic<bool>* shouldCancel = nullptr) const;

    /** Refines `approximateBpm` (within about ±1%) by maximising the Fourier magnitude of the attack envelope at the
        beat frequency and its first harmonics, starting at the first audible block. Returns `approximateBpm` if
        there is too little audio. Any thread except the audio thread. */
    static double refineBpm(const AnalysisFeatures& features, double approximateBpm,
                            const std::atomic<bool>* shouldCancel = nullptr);

private:
    TempoOptions options;
};

} // namespace gedit::dsp::analysis
