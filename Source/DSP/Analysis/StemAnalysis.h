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

#include "DSP/Analysis/FeatureExtractor.h"
#include "DSP/Analysis/TrackAnalyser.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <vector>

namespace gedit::dsp::analysis
{

/** What a separated stem contains, so the stem analysers know which stems to mix for beats and key. */
enum class StemRole
{
    drums,
    bass,
    vocals,
    instrumental, ///< everything but the vocals (2-stem separation)
    other         ///< anything else (melody, keys, a stem of unknown content)
};

/** Guesses a stem's role from its name ("Drums", "Vocals", "Bass", "Instrumental", ...); `other` when unsure. */
StemRole stemRoleFromName(const juce::String& name);

/** One stem handed to the stem analysers. The buffer is not owned and must outlive the call; it must have the same
    sample rate as the mix and be lined up with it (sample 0 = sample 0 of the mix). */
struct StemInput
{
    juce::String name;
    StemRole role = StemRole::other;
    const juce::AudioBuffer<float>* audio = nullptr;
};

/** A span of time in seconds from the start of the audio. */
struct TimeRange
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;

    double getLength() const noexcept { return endSeconds - startSeconds; }
};

//==============================================================================
/** Settings for findVocalSections. Levels are in dB relative to the loudest block of the stem. */
struct VocalActivityOptions
{
    int blockSize = 2048;           ///< FFT size of a block (a power of two); blocks overlap by half
    double onThresholdDb = -24.0;   ///< a section starts when a block gets this loud...
    double offThresholdDb = -34.0;  ///< ...and ends when blocks fall below this (hysteresis)
    double absoluteFloorDb = -55.0; ///< blocks quieter than this (dBFS) are never vocal, however quiet the stem
    double maxFlatness = 0.35;      ///< spectral flatness (0 tonal .. ~0.56 white noise) above which a block is noise
    double minSectionSeconds = 1.0; ///< shorter sections are dropped (after merging)
    double mergeGapSeconds = 0.5;   ///< sections closer than this are joined
};

/** Finds where a vocal stem has singing or rapping: per-block RMS with hysteresis, gated by spectral flatness so that
    noisy bleed (hi-hats, reverb wash) does not count, then short gaps merged and short blips dropped.
    Returns sections in time order. Any thread except the audio thread. */
std::vector<TimeRange> findVocalSections(const juce::AudioBuffer<float>& vocalStem, double sampleRate,
                                         const VocalActivityOptions& options = {});

//==============================================================================
/** Level of a buffer, over all channels. Silence gives `silenceDb`. */
struct StemLevels
{
    static constexpr double silenceDb = -120.0;

    double peakDb = silenceDb;     ///< sample peak, dBFS
    double rmsDb = silenceDb;      ///< RMS over the whole buffer, dBFS
    double loudnessDb = silenceDb; ///< approximate loudness: RMS of 400 ms blocks, gated like LUFS (no K-weighting)
};

/** Measures peak, RMS and approximate loudness. Any thread except the audio thread. */
StemLevels measureLevels(const juce::AudioBuffer<float>& audio, double sampleRate);

/** How clean one separated stem is. */
struct StemQualityReport
{
    juce::String name;
    StemRole role = StemRole::other;
    StemLevels levels;

    /** Stem energy relative to the mix in dB (0 = as loud as the mix, -3 = half its energy). */
    double energyRelativeToMixDb = StemLevels::silenceDb;

    /** 0..1: how much this stem's spectrum looks like another stem's while both play (1 = a copy of another stem).
        The worst pair, averaged over the blocks where both are audible. */
    double bleedScore = 0.0;

    /** 0..1, higher is cleaner: (1 - bleed) * (1 - share of the mix energy the stems do not explain). */
    double confidence = 1.0;

    /** One confidence value per `StemSetQualityReport::stripSeconds` of audio, for a timeline. */
    std::vector<float> confidenceStrip;
};

/** Quality of a whole set of stems against the mix they were separated from. */
struct StemSetQualityReport
{
    std::vector<StemQualityReport> stems; ///< same order as the input

    /** pairwiseBleed[i][j]: normalised spectral correlation of stems i and j (0..1), averaged over the blocks where
        both play. The diagonal is 1. */
    std::vector<std::vector<double>> pairwiseBleed;

    /** Energy of (mix - sum of stems) relative to the mix in dB; about -30 or lower means the stems add back up to the
        mix. StemLevels::silenceDb when they null perfectly. */
    double nullResidualDb = StemLevels::silenceDb;

    /** RMS of (mix - sum of stems) in dBFS. */
    double nullResidualRmsDb = StemLevels::silenceDb;

    double overallBleedScore = 0.0; ///< mean of the stems' bleed scores
    double overallConfidence = 1.0; ///< mean of the stems' confidences

    double stripSeconds = 1.0;          ///< length of audio covered by one strip value
    std::vector<float> confidenceStrip; ///< mean of the stems' strips
};

/** Settings for analyseStemQuality. */
struct StemQualityOptions
{
    int blockSize = 2048;         ///< FFT size of a correlation block (a power of two); blocks do not overlap
    double activeFloorDb = -60.0; ///< blocks quieter than this (dBFS RMS) count as silent for that stem
    double stripSeconds = 1.0;    ///< resolution of the confidence strips
};

/** Measures levels, bleed and the null residual of `stems` against `mix`. The analysis covers the shortest of the
    buffers. Fails when there is no stem or no audio, or when `shouldCancel` becomes true.
    Any thread except the audio thread. */
juce::Result analyseStemQuality(const juce::AudioBuffer<float>& mix, const std::vector<StemInput>& stems,
                                double sampleRate, StemSetQualityReport& report, const StemQualityOptions& options = {},
                                const std::atomic<bool>* shouldCancel = nullptr);

//==============================================================================
/** The mixes that beats and key are best detected from. */
struct StemAnalysisMixes
{
    juce::AudioBuffer<float> rhythm;   ///< drums + bass; without them, every stem but the vocals
    juce::AudioBuffer<float> harmonic; ///< every stem but drums; every stem when only drums are given
};

/** Sums the stems into the rhythm and harmonic mixes. The channel count is the most any stem has (mono stems go to
    every channel); the length is the longest stem's. Any thread except the audio thread. */
StemAnalysisMixes buildStemAnalysisMixes(const std::vector<StemInput>& stems);

/** Tempo, beat grid and key from stems rather than the full mix: tempo and grid come from analyseTrack on the rhythm
    mix (no vocals or pads to confuse it), the key from analyseTrack on the harmonic mix (no drums smearing the
    chroma). Fails like analyseTrack does on the rhythm mix; a key that cannot be found leaves `result.key` empty.
    Any thread except the audio thread. */
juce::Result analyseTrackFromStems(const std::vector<StemInput>& stems, double sampleRate,
                                   const AnalysisOptions& options, TrackAnalysis& result,
                                   const std::atomic<bool>* shouldCancel = nullptr,
                                   const ProgressCallback& onProgress = {});

//==============================================================================
/** Everything the Stems panel shows about a separated track. */
struct StemAnalysis
{
    std::vector<TimeRange> vocalSections; ///< empty when no stem has the vocals role
    StemSetQualityReport quality;
};

/** Runs findVocalSections on the first vocals stem (if any) and analyseStemQuality.
    Any thread except the audio thread. */
juce::Result analyseStems(const juce::AudioBuffer<float>& mix, const std::vector<StemInput>& stems, double sampleRate,
                          StemAnalysis& result, const std::atomic<bool>* shouldCancel = nullptr);

} // namespace gedit::dsp::analysis
