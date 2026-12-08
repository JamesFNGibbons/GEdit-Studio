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

namespace gedit::dsp
{

/** Autoregressive (linear-prediction) modelling for audio restoration: fitting, and least-squares AR
    interpolation of missing samples (the LSAR method of Janssen, Veldhuis and Vries, as used for
    click removal by Vaseghi and Rayner and by Godsill and Rayner, "Digital Audio Restoration", 1998).

    Conventions: an AR model of order p predicts x[n] from the p samples before it,
        x[n] ~ sum_{i=0}^{p-1} a[i] x[n - 1 - i],
    so the prediction error (excitation) is e[n] = x[n] - sum a[i] x[n - 1 - i]. For a stationary
    process the same coefficients predict backwards, x[n] ~ sum a[i] x[n + 1 + i].

    Stateless; every function may be called from any thread. Offline code: functions allocate
    scratch. */
class ArModel
{
public:
    /** Adds the autocorrelation r[0..order] of the Hann-weighted x[0, numSamples) into `r` (so the
        autocorrelations of several segments, e.g. either side of a gap, can be summed). */
    static void accumulateAutocorrelation(const float* x, int numSamples, int order, double* r);

    /** Levinson-Durbin recursion: from r[0..order] to the `order` prediction coefficients `a`. Adds a
        tiny white-noise correction so near-singular (pure-tone) input stays solvable. Returns false,
        with `a` zeroed, when r[0] is effectively zero (silence). The resulting predictor is always
        minimum-phase. */
    static bool levinson(const double* r, int order, double* a);

    /** Covariance-method (least-squares) fit over x[0, numSamples), using only the prediction
        equations whose p + 1 samples are all usable: a sample is unusable where `exclude` (may be
        nullptr) is non-zero. Used where much of the data is missing, e.g. around clipped peaks.
        Returns false when there are fewer than 2 * order usable equations or the system is
        singular. */
    static bool fitCovariance(const double* x, int numSamples, const unsigned char* exclude, int order, double* a);

    /** Least-squares AR interpolation: replaces every x[i] where `unknown[i]` is non-zero with the
        values that minimise the total squared excitation of the model `a` (order `order`) over
        x[0, numSamples). Unknown samples must lie in [order, numSamples - order). Unknowns may be
        scattered; the normal equations are a banded Toeplitz-structured system solved by banded
        Cholesky in O(m * order^2).

        Optional one-sided bounds (both arrays numSamples long, or both nullptr): where boundSign[i]
        is +1 the result must be >= bound[i], where -1 it must be <= bound[i]. Violating samples are
        pinned to their bound and the rest re-solved (an active-set iteration), which is how clipped
        peaks are reconstructed to exceed the clip level. Returns false if the system could not be
        solved (x is then unchanged at the unknown positions). */
    static bool interpolate(double* x, int numSamples, const unsigned char* unknown, const double* a, int order,
                            const signed char* boundSign = nullptr, const double* bound = nullptr);

    /** Repairs x[gapStart, gapEnd) in place: fits an AR model of up to `order` on up to `context`
        samples either side of the gap (excluding the gap) and fills it by LSAR interpolation,
        retrying at lower orders if the system is numerically unsolvable. Falls back to a straight
        line when the surroundings are silent or too short (then *usedFallback, if given, is set).
        Returns false only when nothing could be done (no room for any context). */
    static bool repairGap(float* x, int numSamples, int gapStart, int gapEnd, int order, int context,
                          bool* usedFallback = nullptr);

private:
    ArModel() = delete;
};

} // namespace gedit::dsp
