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

#include <juce_core/juce_core.h>

#include <cstdint>
#include <vector>

namespace gedit::engine
{

/** A peak mipmap of a stereo signal, for a DJ-style waveform that shows the real peaks and troughs at
    every zoom: per bucket of samples, the lowest and highest sample on either channel (exact floats,
    never interpolated), the RMS of both channels and the most gain reduction a master chain applied
    there.

    Level 0 has a bucket per samplesPerBucket samples; each coarser level merges levelFactor buckets of
    the one below. Memory is bounded: about 11 bytes per level-0 bucket plus a third for the coarser
    levels (about 3 MB for five minutes at 44.1 kHz). RMS is stored in steps of 1 / rmsSteps and gain
    reduction in steps of 1 / reductionSteps dB.

    Built by WaveformPeaksBuilder; immutable afterwards, so it can be shared across threads
    (std::shared_ptr<const ...>). Every method is const and safe on any thread. */
class WaveformPeaks
{
public:
    static constexpr int samplesPerBucket = 64;
    static constexpr int levelFactor = 4;
    static constexpr float rmsSteps = 16384.0f;   ///< RMS resolution (up to 4.0, +12 dBFS)
    static constexpr float reductionSteps = 4.0f; ///< gain-reduction resolution per dB (up to 63.75 dB)

    /** One bucket, or several merged. */
    struct Bucket
    {
        float min = 0.0f, max = 0.0f; ///< lowest and highest sample on either channel
        float rms = 0.0f;             ///< RMS over both channels
        float reductionDb = 0.0f;     ///< most gain reduction, in dB as a positive number (0: none)

        /** The largest magnitude. */
        float getPeak() const noexcept { return juce::jmax(-min, max); }
    };

    /** The rate the samples were taken at (0 when empty). */
    double getSampleRate() const noexcept { return sampleRate; }
    /** Samples summarised. */
    juce::int64 getLengthInSamples() const noexcept { return length; }
    bool isEmpty() const noexcept { return length <= 0 || levels.empty(); }

    int getNumLevels() const noexcept { return static_cast<int>(levels.size()); }
    /** Samples per bucket at `level` (64, 256, 1024...). */
    static juce::int64 getBucketSize(int level) noexcept;
    /** Buckets at `level` (0 for a level that doesn't exist). */
    juce::int64 getNumBuckets(int level) const noexcept;
    /** One bucket, decoded. Out of range: a silent bucket. */
    Bucket getBucket(int level, juce::int64 index) const noexcept;

    /** The coarsest level whose buckets are no longer than `samplesPerPixel` (level 0 below that). */
    int chooseLevel(double samplesPerPixel) const noexcept;

    /** Everything in samples [startSample, endSample) merged into one bucket: the lowest minimum, the
        highest maximum, the most reduction and the RMS of the whole stretch. Uses the coarsest level
        whose buckets fit the range, so it is cheap at any zoom; buckets that overlap the range's edges
        are included whole, so a peak is never lost between two calls. A range shorter than a bucket
        returns the level-0 bucket it falls in. Clamped to the signal. */
    Bucket summarise(juce::int64 startSample, juce::int64 endSample) const noexcept;

    /** The whole signal's largest magnitude. */
    float getPeak() const noexcept;

    /** The share (0..1) of the signal where the gain reduction is more than `db` dB. */
    double getShareWithReductionOver(float db) const noexcept;

    /** Bytes the buckets take. */
    size_t getMemoryBytes() const noexcept;

    /** Peak-to-RMS ratio of a bucket in dB (the crest factor; 0 for silence). */
    static float getCrestDb(const Bucket& bucket) noexcept;

private:
    friend class WaveformPeaksBuilder;

    struct Level
    {
        std::vector<float> mins, maxs;
        std::vector<std::uint16_t> rms;
        std::vector<std::uint8_t> reduction;
    };

    /** Samples in bucket `index` of `level` (the last one may be short). */
    juce::int64 samplesIn(int level, juce::int64 index) const noexcept;

    std::vector<Level> levels;
    double sampleRate = 0.0;
    juce::int64 length = 0;
};

/** Builds a WaveformPeaks from stereo audio fed in pieces of any size: the result is the same however
    the signal is cut up. Coarser levels are merged from the exact values of the finer ones (not from
    the stored, rounded RMS), so every level is as accurate as level 0.

    Owned by whoever is analysing (e.g. MasterPreviewJob); one thread at a time. process() appends to
    vectors, so it is not for the audio thread. */
class WaveformPeaksBuilder
{
public:
    /** Starts a new mipmap. `expectedSamples`, if known, reserves room up front. Any thread. */
    void prepare(double sampleRate, juce::int64 expectedSamples = 0);

    /** Adds `numSamples` more samples (`right` may be null for mono). `reductionDb` is the gain
        reduction applied to these samples, 0 or negative as DeviceChain::getGainReductionDb reports
        it. */
    void process(const float* left, const float* right, int numSamples, float reductionDb = 0.0f);

    /** Samples added so far. */
    juce::int64 getSamplesProcessed() const noexcept { return peaks.length; }

    /** A read-only copy of everything finished so far, for drawing a render as it streams in. Level 0
        holds its finished buckets (the one still filling is left out, so the snapshot covers a whole
        number of 64-sample buckets); every coarser level holds its finished buckets plus a provisional
        last one merging the rest, so every level covers the same samples and summarise() works on it
        at any zoom. The finished buckets are exactly those finish() will return. Copies the buckets
        (about 11 bytes per 64 samples: a few MB at most); the builder carries on unchanged. */
    WaveformPeaks snapshot() const;

    /** Flushes the partly filled buckets and returns the mipmap; the builder is then empty until
        prepared again. */
    WaveformPeaks finish();

private:
    struct Accumulator
    {
        float min = 0.0f, max = 0.0f, reduction = 0.0f;
        double sumSquares = 0.0;
        juce::int64 frames = 0;
        int children = 0; ///< finer buckets merged in (levels above 0)

        bool isEmpty() const noexcept { return frames == 0; }
        void merge(const Accumulator& other) noexcept;
    };

    /** Appends `acc` to `level` as one bucket. */
    static void store(WaveformPeaks::Level& level, const Accumulator& acc);
    /** A copy of `from` with room for `extra` more buckets. */
    static WaveformPeaks::Level copyLevel(const WaveformPeaks::Level& from, size_t extra);

    /** Stores the pending bucket of `level` and, if `mergeUp`, merges it into the level above. */
    void emit(size_t level, bool mergeUp);

    WaveformPeaks peaks;
    std::vector<Accumulator> pending; ///< the bucket being filled, per level
};

} // namespace gedit::engine
