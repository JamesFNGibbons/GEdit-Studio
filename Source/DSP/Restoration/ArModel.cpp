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

#include "DSP/Restoration/ArModel.h"

#include "DSP/Restoration/RestorationMath.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gedit::dsp
{

using restoration::toSize;

namespace
{

/** Dense Cholesky solve of the symmetric positive-definite n x n system m x = v (row-major `m` is
    overwritten). Returns false if the matrix is not positive definite. */
bool solveCholesky(std::vector<double>& matrix, std::vector<double>& rhs, int n)
{
    auto* m = matrix.data();
    auto* v = rhs.data();
    for (int j = 0; j < n; ++j)
    {
        for (int i = 0; i <= j; ++i)
        {
            auto sum = m[j * n + i];
            for (int k = 0; k < i; ++k)
                sum -= m[j * n + k] * m[i * n + k];
            if (i == j)
            {
                if (!(sum > 0.0))
                    return false;
                m[j * n + j] = std::sqrt(sum);
            }
            else
            {
                m[j * n + i] = sum / m[i * n + i];
            }
        }
    }

    for (int j = 0; j < n; ++j)
    {
        auto sum = v[j];
        for (int k = 0; k < j; ++k)
            sum -= m[j * n + k] * v[k];
        v[j] = sum / m[j * n + j];
    }
    for (int j = n - 1; j >= 0; --j)
    {
        auto sum = v[j];
        for (int k = j + 1; k < n; ++k)
            sum -= m[k * n + j] * v[k];
        v[j] = sum / m[j * n + j];
    }
    return true;
}

/** Fills x[gapStart, gapEnd) with a straight line between its neighbours. */
void fillLinear(float* x, int numSamples, int gapStart, int gapEnd)
{
    const auto left = gapStart > 0 ? static_cast<double>(x[gapStart - 1]) : 0.0;
    const auto right = gapEnd < numSamples ? static_cast<double>(x[gapEnd]) : left;
    const auto length = gapEnd - gapStart + 1;
    for (int i = gapStart; i < gapEnd; ++i)
    {
        const auto t = static_cast<double>(i - gapStart + 1) / static_cast<double>(length);
        x[i] = static_cast<float>(left + (right - left) * t);
    }
}

} // namespace

void ArModel::accumulateAutocorrelation(const float* x, int numSamples, int order, double* r)
{
    if (numSamples <= 0)
        return;

    std::vector<double> weighted(toSize(numSamples));
    auto* w = weighted.data();
    for (int n = 0; n < numSamples; ++n)
    {
        // A Hann taper sampled at the half points, so a short segment keeps no zero end samples.
        const auto taper =
            0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * (n + 0.5) / static_cast<double>(numSamples));
        w[n] = taper * static_cast<double>(x[n]);
    }

    for (int k = 0; k <= order && k < numSamples; ++k)
    {
        double sum = 0.0;
        for (int n = k; n < numSamples; ++n)
            sum += w[n] * w[n - k];
        r[k] += sum;
    }
}

bool ArModel::levinson(const double* r, int order, double* a)
{
    std::fill(a, a + order, 0.0);
    if (order <= 0 || !(r[0] > 1.0e-24))
        return false;

    // White-noise correction: lifts the diagonal very slightly so pure tones stay solvable.
    auto error = r[0] * (1.0 + 1.0e-9);
    std::vector<double> previous(toSize(order));
    auto* prev = previous.data();

    for (int i = 0; i < order; ++i)
    {
        auto acc = r[i + 1];
        for (int j = 0; j < i; ++j)
            acc -= a[j] * r[i - j];
        const auto k = acc / error;

        std::copy(a, a + i, prev);
        a[i] = k;
        for (int j = 0; j < i; ++j)
            a[j] = prev[j] - k * prev[i - 1 - j];

        error *= 1.0 - k * k;
        if (!(error > r[0] * 1.0e-14))
            break; // numerically exhausted: the model so far already predicts the data
    }
    return true;
}

bool ArModel::fitCovariance(const double* x, int numSamples, const unsigned char* exclude, int order, double* a)
{
    const int p = order;
    std::fill(a, a + p, 0.0);
    if (p <= 0 || numSamples <= p)
        return false;

    std::vector<double> matrix(toSize(p * p), 0.0), rhs(toSize(p), 0.0);
    auto* m = matrix.data();
    auto* v = rhs.data();
    int equations = 0;
    int lastExcluded = -1;

    for (int t = 0; t < numSamples; ++t)
    {
        if (exclude != nullptr && exclude[t] != 0)
            lastExcluded = t;
        if (t < p || lastExcluded >= t - p)
            continue;

        ++equations;
        const auto target = x[t];
        for (int i = 0; i < p; ++i)
        {
            const auto xi = x[t - 1 - i];
            v[i] += target * xi;
            for (int j = 0; j <= i; ++j)
                m[i * p + j] += xi * x[t - 1 - j];
        }
    }

    if (equations < 2 * p)
        return false;

    double trace = 0.0;
    for (int i = 0; i < p; ++i)
    {
        trace += m[i * p + i];
        for (int j = 0; j < i; ++j)
            m[j * p + i] = m[i * p + j];
    }
    if (!(trace > 1.0e-24))
        return false;

    // Diagonal loading keeps the fit stable on near-singular (tonal) data.
    const auto loading = 1.0e-7 * trace / p;
    for (int i = 0; i < p; ++i)
        m[i * p + i] += loading;

    if (!solveCholesky(matrix, rhs, p))
        return false;

    for (int i = 0; i < p; ++i)
    {
        if (!std::isfinite(v[i]))
            return false;
        a[i] = v[i];
    }
    return true;
}

bool ArModel::interpolate(double* x, int numSamples, const unsigned char* unknown, const double* a, int order,
                          const signed char* boundSign, const double* bound)
{
    const int p = order;
    if (p <= 0)
        return false;

    // Excitation filter b = [1, -a], and its autocorrelation, which gives the (Toeplitz) normal matrix.
    std::vector<double> bVector(toSize(p + 1)), rbVector(toSize(p + 1));
    auto* b = bVector.data();
    auto* rb = rbVector.data();
    b[0] = 1.0;
    for (int i = 0; i < p; ++i)
        b[i + 1] = -a[i];
    for (int k = 0; k <= p; ++k)
    {
        double sum = 0.0;
        for (int i = 0; i + k <= p; ++i)
            sum += b[i] * b[i + k];
        rb[k] = sum;
    }

    std::vector<unsigned char> knownVector(toSize(numSamples));
    auto* known = knownVector.data();
    std::vector<int> positions;
    for (int i = 0; i < numSamples; ++i)
    {
        known[i] = static_cast<unsigned char>(unknown[i] != 0 ? 0 : 1);
        if (unknown[i] != 0)
        {
            if (i < p || i >= numSamples - p)
                return false;
            positions.push_back(i);
        }
    }

    std::vector<double> knownResidualVector(toSize(numSamples), 0.0);
    auto* knownResidual = knownResidualVector.data();
    std::vector<double> rhsVector, bandVector;
    std::vector<int> remaining;

    for (int iteration = 0; iteration < 16 && !positions.empty(); ++iteration)
    {
        const auto m = static_cast<int>(positions.size());
        const auto* pos = positions.data();

        // The excitation due to the known samples alone, for every equation an unknown takes part in.
        const int low = pos[0];
        const int high = pos[m - 1] + p;
        for (int t = low; t <= high; ++t)
        {
            double sum = 0.0;
            for (int i = 0; i <= p; ++i)
                if (known[t - i] != 0)
                    sum += b[i] * x[t - i];
            knownResidual[t] = sum;
        }

        rhsVector.assign(toSize(m), 0.0);
        auto* rhs = rhsVector.data();
        for (int j = 0; j < m; ++j)
        {
            double sum = 0.0;
            for (int i = 0; i <= p; ++i)
                sum += b[i] * knownResidual[pos[j] + i];
            rhs[j] = -sum;
        }

        // Half bandwidth (in unknown-index space) of the normal matrix.
        int width = 0;
        for (int j = 0; j < m; ++j)
        {
            int l = j + 1;
            while (l < m && pos[l] - pos[j] <= p)
                ++l;
            width = std::max(width, l - 1 - j);
        }

        const int stride = width + 1;
        bandVector.assign(toSize(m * stride), 0.0);
        auto* band = bandVector.data();
        // band[row * stride + (row - col)] holds L(row, col) for row - width <= col <= row.
        // A very tonal model makes the normal matrix nearly singular, and rounding can then give a
        // non-positive pivot: retry with more diagonal loading rather than give up.
        bool factorised = false;
        for (double loading = 1.0e-9; loading < 1.0 && !factorised; loading *= 100.0)
        {
            factorised = true;
            for (int j = 0; j < m && factorised; ++j)
            {
                for (int i = std::max(0, j - width); i <= j; ++i)
                {
                    const int distance = pos[j] - pos[i];
                    auto sum = distance <= p ? rb[distance] : 0.0;
                    if (i == j)
                        sum += loading * rb[0];
                    for (int k = std::max(0, j - width); k < i; ++k)
                        sum -= band[j * stride + (j - k)] * band[i * stride + (i - k)];

                    if (i == j)
                    {
                        if (!(sum > 0.0))
                        {
                            factorised = false;
                            break;
                        }
                        band[j * stride] = std::sqrt(sum);
                    }
                    else
                    {
                        band[j * stride + (j - i)] = sum / band[i * stride];
                    }
                }
            }
        }
        if (!factorised)
            return false;

        for (int j = 0; j < m; ++j)
        {
            auto sum = rhs[j];
            for (int k = std::max(0, j - width); k < j; ++k)
                sum -= band[j * stride + (j - k)] * rhs[k];
            rhs[j] = sum / band[j * stride];
        }
        for (int j = m - 1; j >= 0; --j)
        {
            auto sum = rhs[j];
            for (int k = j + 1; k <= std::min(m - 1, j + width); ++k)
                sum -= band[k * stride + (k - j)] * rhs[k];
            rhs[j] = sum / band[j * stride];
        }

        for (int j = 0; j < m; ++j)
            if (!std::isfinite(rhs[j]))
                return false;

        for (int j = 0; j < m; ++j)
            x[pos[j]] = rhs[j];

        if (boundSign == nullptr || bound == nullptr)
            return true;

        remaining.clear();
        bool anyViolation = false;
        for (int j = 0; j < m; ++j)
        {
            const int index = pos[j];
            const auto sign = boundSign[index];
            if ((sign > 0 && x[index] < bound[index]) || (sign < 0 && x[index] > bound[index]))
            {
                x[index] = bound[index];
                known[index] = 1;
                anyViolation = true;
            }
            else
            {
                remaining.push_back(index);
            }
        }

        if (!anyViolation)
            return true;
        positions.swap(remaining);
    }
    return true;
}

bool ArModel::repairGap(float* x, int numSamples, int gapStart, int gapEnd, int order, int context, bool* usedFallback)
{
    if (usedFallback != nullptr)
        *usedFallback = false;
    gapStart = std::max(0, gapStart);
    gapEnd = std::min(numSamples, gapEnd);
    const int length = gapEnd - gapStart;
    if (length <= 0)
        return true;

    const auto fallBack = [&]
    {
        fillLinear(x, numSamples, gapStart, gapEnd);
        if (usedFallback != nullptr)
            *usedFallback = true;
        return true;
    };

    const int maxOrder = std::min({order, gapStart, numSamples - gapEnd});
    if (maxOrder < 2)
    {
        if (gapStart == 0 && gapEnd == numSamples)
            return false;
        return fallBack();
    }

    const int before = std::min(context, gapStart);
    const int after = std::min(context, numSamples - gapEnd);

    // The model is fitted by least squares (covariance method) on the unwindowed context, skipping
    // every prediction equation that touches the gap. The windowed autocorrelation method smears
    // closely spaced partials together over a short context (a Hann main lobe over 512 samples is
    // +-170 Hz at 44.1 kHz), and a model that cannot resolve them fills the gap at only ~10 dB SNR.
    const int fitStart = gapStart - before;
    const int fitLength = before + length + after;
    std::vector<double> fitData(toSize(fitLength));
    std::vector<unsigned char> fitExclude(toSize(fitLength), 0);
    for (int i = 0; i < fitLength; ++i)
    {
        fitData[toSize(i)] = static_cast<double>(x[fitStart + i]);
        if (i >= before && i < before + length)
            fitExclude[toSize(i)] = 1;
    }

    // Try the requested order, then lower ones if the system proves numerically unsolvable.
    for (int p = maxOrder; p >= 2; p /= 2)
    {
        std::vector<double> r(toSize(p + 1), 0.0), a(toSize(p), 0.0);
        if (!fitCovariance(fitData.data(), fitLength, fitExclude.data(), p, a.data()))
        {
            accumulateAutocorrelation(x + gapStart - before, before, p, r.data());
            accumulateAutocorrelation(x + gapEnd, after, p, r.data());
            if (!levinson(r.data(), p, a.data()))
                return fallBack(); // silent surroundings
        }

        const int windowStart = gapStart - p;
        const int windowLength = length + 2 * p;
        std::vector<double> window(toSize(windowLength));
        std::vector<unsigned char> unknown(toSize(windowLength), 0);
        auto* w = window.data();
        auto* u = unknown.data();
        for (int i = 0; i < windowLength; ++i)
        {
            w[i] = static_cast<double>(x[windowStart + i]);
            u[i] = static_cast<unsigned char>((i >= p && i < p + length) ? 1 : 0);
        }

        if (interpolate(w, windowLength, u, a.data(), p))
        {
            for (int i = 0; i < length; ++i)
                x[gapStart + i] = static_cast<float>(w[p + i]);
            return true;
        }
    }
    return fallBack();
}

} // namespace gedit::dsp
