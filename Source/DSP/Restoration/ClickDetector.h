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

#include <vector>

namespace gedit::dsp
{

/** How ClickDetector finds impulsive noise. Sizes are in samples. */
struct ClickDetectorSettings
{
    /** AR order of the detection model. */
    int order = 24;
    /** Samples per AR frame (the model is refitted every frame, on a window 2x as long). */
    int frameSize = 1024;
    /** Detection threshold in robust standard deviations of the excitation (lower = more sensitive). */
    double threshold = 6.5;
    /** Flagged samples closer than this belong to the same click. */
    int mergeDistance = 44;
    /** Extra samples repaired either side of a click. */
    int padding = 2;
    /** Longer clusters are not clicks (they are left alone, typically genuine transients). */
    int maxLength = 882;
    /** The threshold never drops below absoluteFloor + relativeFloor * frame RMS, so clean or
        synthetic material with a near-zero excitation doesn't flag rounding noise. */
    double absoluteFloor = 2.0e-5;
    double relativeFloor = 1.0e-3;
    /** Grow each click over the neighbouring samples that only one prediction direction flags
        (at most 2 * order each side), so longer or ringing clicks are covered whole. */
    bool extendSingleSided = false;
    /** Refit each frame's model without the samples the first fit flags as outliers (covariance
        method), so a click in the fit window can't teach the model to predict it. Costlier. */
    bool robustFit = false;
};

/** A run of samples [start, end) judged to be a click, in buffer indices. */
struct ClickRegion
{
    int start = 0;
    int end = 0;
};

/** What ClickDetector::detectAndRepair does with what it finds. */
struct ClickRepairOptions
{
    /** Detect-and-repair passes; the second pass refits the models on repaired data, which finds
        clicks the first pass's click-polluted models hid. */
    int passes = 2;
    /** Skip clusters followed by a sustained level rise (a musical onset, not a click). */
    bool preserveTransients = true;
    /** Span compared before and after a cluster for the onset test. */
    int onsetSpan = 220;
    /** Gaps up to this long are clicks, interpolated with an order of 2 * length + 8 (within
        [shortOrderMin, shortOrderMax]); longer ones are pops, interpolated with longOrder. */
    int shortGap = 132;
    int shortOrderMin = 16;
    int shortOrderMax = 64;
    int longOrder = 100;
    /** At least this many samples either side are used to fit the interpolation model. */
    int minContext = 512;
};

/** Finds clicks with the AR excitation test of Vaseghi and Rayner / Godsill and Rayner: an AR model
    is fitted to each frame, and samples where both the forward and the backward prediction errors
    exceed `threshold` robust (median-absolute-deviation) standard deviations are flagged. Requiring
    both directions localises a click to its own samples (the forward error smears p samples after it,
    the backward error p samples before). Flagged samples are clustered and padded into regions.

    Owns scratch buffers, so one instance per thread. Offline (worker thread). */
class ClickDetector
{
public:
    explicit ClickDetector(const ClickDetectorSettings& settingsToUse);

    const ClickDetectorSettings& getSettings() const noexcept { return settings; }

    /** Appends to `regions` the clicks found in x[begin, end) (clamped so the model has `order`
        samples of context on both sides) of a buffer `length` samples long. Regions are sorted,
        and clamped to [order, length - order). */
    void detect(const float* x, int length, int begin, int end, std::vector<ClickRegion>& regions);

    /** Detects clicks that start in [blockBegin, blockEnd) (looking ahead to the end of the buffer
        for their extent) and repairs them in place by least-squares AR interpolation
        (ArModel::repairGap). Appends the repaired regions to `repaired` and returns how many new
        clicks were repaired (a region re-found by a later pass counts once). */
    int detectAndRepair(float* x, int length, int blockBegin, int blockEnd, const ClickRepairOptions& options,
                        std::vector<ClickRegion>& repaired);

    /** True when the signal after [start, end) is clearly louder than before it and stays so: a
        musical onset rather than a click. `span` samples are compared on each side. */
    static bool looksLikeOnset(const float* x, int length, int start, int end, int span) noexcept;

    /** Repairs that had to fall back to a straight line (the AR interpolation failed). */
    int getNumFallbacks() const noexcept { return numFallbacks; }

private:
    void refitWithoutOutliers(const float* x, int fitStart, int fitEnd);

    ClickDetectorSettings settings;
    std::vector<double> autocorrelation, coefficients, forwardError, backwardError, magnitudes;
    std::vector<double> fitData, fitResidual, robustCoefficients;
    std::vector<unsigned char> flags, fitExclude;
    std::vector<ClickRegion> found;
    int numFallbacks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClickDetector)
};

} // namespace gedit::dsp
