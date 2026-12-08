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

#include "DSP/Restoration/RestorationStage.h"

#include <vector>

namespace gedit::dsp
{

/** The extremes of each channel, from which Declipper derives its clip thresholds. */
struct ClipLevels
{
    std::vector<float> maximum, minimum;
};

/** Measures ClipLevels in one pass over a stream (the clip level of a clipped file is its peak:
    the plateaus sit exactly there). Worker thread. */
class ClipLevelScanner
{
public:
    explicit ClipLevelScanner(int numChannelsToUse);

    void addBlock(const float* const* channels, int numSamples);
    const ClipLevels& getLevels() const noexcept { return levels; }

private:
    ClipLevels levels;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipLevelScanner)
};

/** De-clip: reconstructs clipped peaks by constrained least-squares AR interpolation (Godsill and
    Rayner; Harvilla and Stern's constrained variant).

    - Detection: per channel, a sample is clipped when it is within a tolerance of the channel's
      extreme (from ClipLevelScanner; only extremes beyond 0.05 count) and belongs to a run of at
      least 3 such samples (2 at strength > 0.75) and at most 20 ms. The tolerance grows with
      strength (0.02 % to 2 % of the level), which also catches the soft plateaus of analogue or
      limiter clipping.
    - Model: an AR model (order 24 at 44.1 kHz) fitted by the covariance method on the unclipped
      samples within 1024 samples of the runs (equations touching clipped samples are skipped).
    - Reconstruction: runs close together (within 2048 samples) are solved jointly by LSAR, with
      the constraint that every reconstructed sample lies beyond the clipped value in its original
      direction (>= it on positive plateaus, <= on negative): an active-set iteration pins any
      violating sample to the bound and re-solves.
    - Headroom: restored peaks exceed the old clip level, often beyond 0 dBFS. This stage does not
      change the gain; RestorationProcessor runs a measuring pass first and lowers the output gain
      uniformly so the restored peaks fit (see RestorationProcessor::getLastStats()).

    Blocks of 0.25 s with 0.05 s of restored history and 0.25 s of lookahead. Worker thread. */
class Declipper : public RestorationStage
{
public:
    Declipper(float strength, const ClipLevels& levels, double sampleRate, int numChannelsToUse);
    ~Declipper() override;

    /** True if `levels` has any channel loud enough to be considered for clipping. */
    static bool mayBeClipped(const ClipLevels& levels) noexcept;

    int getNumRunsRepaired() const noexcept { return runsRepaired; }
    juce::int64 getNumSamplesRepaired() const noexcept { return samplesRepaired; }

protected:
    void processBlock(float* const* work, float* const* out) override;

private:
    struct Run
    {
        int start = 0, end = 0, sign = 0;
    };

    int classify(const float* x, const unsigned char* repaired, int index, int channel) const noexcept;
    void repairGroup(float* x, unsigned char* repaired, int length, int channel, const Run* group, int numRuns);

    std::vector<double> positiveThreshold, negativeThreshold;
    const int minRun, maxRun, order, context, groupSpan;
    std::vector<std::vector<unsigned char>> repairedMasks;
    std::vector<Run> runs;
    int blocksSeen = 0, runsRepaired = 0;
    juce::int64 samplesRepaired = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Declipper)
};

} // namespace gedit::dsp
