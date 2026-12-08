/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "DSP/Analysis/BeatTracker.h"
#include "DSP/Analysis/FeatureExtractor.h"
#include "DSP/Analysis/KeyDetector.h"
#include "DSP/Analysis/MusicalKey.h"
#include "DSP/Analysis/TempoDetector.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <optional>
#include <vector>

namespace gedit::dsp::analysis
{

/** The version of the analysis output. Results cached on disk (io::AnalysisCache) are keyed by it, so **bump it
    whenever a change to the analysers changes what they find for the same audio** (a new detector, a tuned threshold,
    a fixed bug), or the app keeps showing results from the old code. */
inline constexpr int analyserVersion = 2;

/** Settings for TrackAnalyser. */
struct AnalysisOptions
{
    TempoOptions tempo;
    BeatTrackerOptions beats;
    KeyProfile keyProfile = KeyProfile::krumhanslKessler;
    bool detectKey = true;

    /** Analysis runs on a mono copy decimated to at least this rate. */
    double analysisSampleRate = 11025.0;

    /** A short id that differs whenever any option differs (16 hex digits), so results analysed with other options
        can be told apart, e.g. in a cache key. Covers every field: extend it when adding one. Any thread. */
    juce::String getFingerprint() const;
};

/** Everything TrackAnalyser finds out about a track. Plain data. */
struct TrackAnalysis
{
    /** Tempo in BPM (about 0.01 BPM precision on steady tracks), or 0 when no beat was found. */
    double bpm = 0.0;

    /** 0..1; below about 0.1 the tempo should not be trusted. */
    double tempoConfidence = 0.0;

    /** `bpm` first, then alternatives such as half and double tempo, for the UI to offer. */
    std::vector<TempoCandidate> tempoCandidates;

    /** Where bar 1 starts, in seconds from the start of the audio; for model::BeatGrid::setFirstBeatSeconds.
        See BeatGridEstimate::firstDownbeatSeconds. */
    double firstBeatSeconds = 0.0;

    /** Grid beats from 0 s to the end of the audio. */
    std::vector<double> beatTimes;

    /** The beats where the music really has them, following any tempo drift (BeatFollower), in seconds: what
        auto-warp pins to the grid (issue #34). Beats with no clear attack are missing. */
    std::vector<double> trackedBeatTimes;

    /** Clear onsets, in seconds (BeatFollower::findTransients): shown as guides for placing warp markers. */
    std::vector<double> transientTimes;

    /** True when bar 1 was placed from beat accents, false when it is simply the first audible beat. */
    bool downbeatFromAccents = false;
    double downbeatConfidence = 0.0;

    /** Time of the first audible sound in seconds. */
    double audioStartSeconds = 0.0;

    /** Detected key, if the track has tonal content. */
    std::optional<MusicalKey> key;
    double keyConfidence = 0.0;

    bool hasTempo() const noexcept { return bpm > 0.0; }
};

/** Offline music analysis of a decoded track: tempo (with candidates), beat grid (beat phase and bar 1) and key.

    Usage: run it on a background job when a track is loaded, then apply `bpm` and `firstBeatSeconds` to the
    model::BeatGrid and show `key`. Memory stays bounded for long files: the work is done on a decimated mono
    stream and the features kept take about 16 MB per hour. A 5-minute track takes about 0.3 s in a Release build.

    Stateless apart from its options. Any thread except the audio thread. */
class TrackAnalyser
{
public:
    TrackAnalyser() = default;
    explicit TrackAnalyser(AnalysisOptions optionsToUse) : options(optionsToUse) {}

    /** Analyses `audio` (any number of channels) at `sampleRate`. On success fills `result`; tempo and key fields may
        still be empty (bpm 0, no key) when the audio has no beat or no tonal content.

        Fails with a user-readable message when the audio is empty, shorter than one second, silent, or when
        `shouldCancel` becomes true (checked regularly). `onProgress` (optional) is called on this thread with values
        rising from 0 to 1. Any thread except the audio thread. */
    juce::Result analyse(const juce::AudioBuffer<float>& audio, double sampleRate, TrackAnalysis& result,
                         const std::atomic<bool>* shouldCancel = nullptr,
                         const ProgressCallback& onProgress = {}) const;

private:
    AnalysisOptions options;
};

/** Convenience wrapper: TrackAnalyser(options).analyse(...). Any thread except the audio thread. */
juce::Result analyseTrack(const juce::AudioBuffer<float>& audio, double sampleRate, const AnalysisOptions& options,
                          TrackAnalysis& result, const std::atomic<bool>* shouldCancel = nullptr,
                          const ProgressCallback& onProgress = {});

} // namespace gedit::dsp::analysis
