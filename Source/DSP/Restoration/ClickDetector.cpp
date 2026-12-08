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

#include "DSP/Restoration/ClickDetector.h"

#include "DSP/Restoration/ArModel.h"
#include "DSP/Restoration/RestorationMath.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp
{

using restoration::toSize;

ClickDetector::ClickDetector(const ClickDetectorSettings& settingsToUse) : settings(settingsToUse)
{
    settings.order = std::max(2, settings.order);
    settings.frameSize = std::max(4 * settings.order, settings.frameSize);
    settings.mergeDistance = std::max(0, settings.mergeDistance);
    settings.padding = std::max(0, settings.padding);
    settings.maxLength = std::max(1, settings.maxLength);
}

void ClickDetector::detect(const float* x, int length, int begin, int end, std::vector<ClickRegion>& regions)
{
    const int p = settings.order;
    begin = std::max(begin, p);
    end = std::min(end, length - p);
    if (end <= begin)
        return;

    const int count = end - begin;
    flags.assign(toSize(count), 0);
    autocorrelation.resize(toSize(p + 1));
    coefficients.resize(toSize(p));
    auto* flag = flags.data();
    const auto* a = coefficients.data();
    const int frame = settings.frameSize;

    for (int frameStart = begin; frameStart < end; frameStart += frame)
    {
        const int frameEnd = std::min(frameStart + frame, end);
        const int fitStart = std::max(0, frameStart - frame / 2);
        const int fitEnd = std::min(length, frameEnd + frame / 2);

        std::fill(autocorrelation.begin(), autocorrelation.end(), 0.0);
        ArModel::accumulateAutocorrelation(x + fitStart, fitEnd - fitStart, p, autocorrelation.data());
        if (!ArModel::levinson(autocorrelation.data(), p, coefficients.data()))
            continue; // silence: nothing to find

        if (settings.robustFit)
            refitWithoutOutliers(x, fitStart, fitEnd);

        const int n = frameEnd - frameStart;
        forwardError.resize(toSize(n));
        backwardError.resize(toSize(n));
        magnitudes.resize(toSize(n));
        auto* ef = forwardError.data();
        auto* eb = backwardError.data();
        auto* mag = magnitudes.data();
        double energy = 0.0;

        for (int i = 0; i < n; ++i)
        {
            const int t = frameStart + i;
            double forward = 0.0, backward = 0.0;
            for (int j = 0; j < p; ++j)
            {
                forward += a[j] * static_cast<double>(x[t - 1 - j]);
                backward += a[j] * static_cast<double>(x[t + 1 + j]);
            }
            const auto value = static_cast<double>(x[t]);
            ef[i] = value - forward;
            eb[i] = value - backward;
            mag[i] = std::abs(ef[i]);
            energy += value * value;
        }

        // Robust scale of the excitation: clicks are sparse, so the median ignores them.
        const auto sigma = 1.4826 * restoration::medianOf(magnitudes);
        const auto rms = std::sqrt(energy / n);
        const auto threshold =
            std::max(settings.threshold * sigma, settings.absoluteFloor + settings.relativeFloor * rms);

        for (int i = 0; i < n; ++i)
        {
            const auto forwardHit = std::abs(ef[i]) > threshold ? 1 : 0;
            const auto backwardHit = std::abs(eb[i]) > threshold ? 2 : 0;
            flag[frameStart - begin + i] = static_cast<unsigned char>(forwardHit | backwardHit);
        }
    }

    // A click's core is where both directions agree (flag 3). The forward error smears up to p
    // samples after a click and the backward error up to p before it, and inside a longer click a
    // click-polluted model may predict part of it; so with extendSingleSided the core grows (at
    // most 2p each side) over the neighbours that the direction predicting from clean data flags:
    // before the core the forward error (its past is clean; the backward error there is only the
    // click's smear), after it the backward error. That covers the whole click without also
    // replacing the up to p good samples each side that the smear would add.
    const auto firstNew = regions.size();
    int i = 0;
    while (i < count)
    {
        if (flag[i] != 3)
        {
            ++i;
            continue;
        }

        int first = i;
        int last = i;
        int j = i + 1;
        while (j < count && j - last <= settings.mergeDistance)
        {
            if (flag[j] == 3)
                last = j;
            ++j;
        }

        if (settings.extendSingleSided)
        {
            const int core = first;
            int misses = 0;
            for (int k = first - 1; k >= 0 && core - k <= 2 * p && misses <= 2; --k)
            {
                if ((flag[k] & 1) != 0)
                {
                    first = k;
                    misses = 0;
                }
                else
                {
                    ++misses;
                }
            }
            const int coreEnd = last;
            misses = 0;
            for (int k = last + 1; k < count && k - coreEnd <= 2 * p && misses <= 2; ++k)
            {
                if ((flag[k] & 2) != 0)
                {
                    last = k;
                    misses = 0;
                }
                else
                {
                    ++misses;
                }
            }
        }

        const int start = std::max(p, begin + first - settings.padding);
        const int stop = std::min(length - p, begin + last + 1 + settings.padding);
        if (stop > start)
        {
            if (regions.size() > firstNew && start <= regions.back().end)
            {
                // Overlaps the previous click once extended: one region.
                regions.back().end = std::max(regions.back().end, stop);
                if (regions.back().end - regions.back().start > settings.maxLength)
                    regions.pop_back();
            }
            else if (stop - start <= settings.maxLength)
            {
                regions.push_back({start, stop});
            }
        }
        i = std::max(j, last + 1);
    }
}

void ClickDetector::refitWithoutOutliers(const float* x, int fitStart, int fitEnd)
{
    // A click inside the fit window pollutes an autocorrelation fit: the model learns to predict
    // part of the click, so only its sharpest samples stand out and the repair leaves the rest.
    // Flag the window's excitation outliers under the first model and refit by the covariance
    // method on only the prediction equations that avoid them.
    const int p = settings.order;
    const int fitLength = fitEnd - fitStart;
    if (fitLength <= 4 * p)
        return;

    fitData.resize(toSize(fitLength));
    fitExclude.assign(toSize(fitLength), 0);
    magnitudes.resize(toSize(fitLength - p));
    auto* data = fitData.data();
    auto* exclude = fitExclude.data();
    auto* mag = magnitudes.data();
    const auto* a = coefficients.data();
    for (int i = 0; i < fitLength; ++i)
        data[i] = static_cast<double>(x[fitStart + i]);
    for (int i = p; i < fitLength; ++i)
    {
        double prediction = 0.0;
        for (int j = 0; j < p; ++j)
            prediction += a[j] * data[i - 1 - j];
        mag[i - p] = std::abs(data[i] - prediction);
    }
    // medianOf reorders, so keep a copy of the magnitudes in order.
    fitResidual.assign(magnitudes.begin(), magnitudes.end());
    const auto sigma = 1.4826 * restoration::medianOf(magnitudes);
    const auto limit = std::max(0.6 * settings.threshold * sigma, settings.absoluteFloor);

    bool anyOutlier = false;
    const auto* residual = fitResidual.data();
    for (int i = p; i < fitLength; ++i)
        if (residual[i - p] > limit)
        {
            exclude[i] = 1;
            anyOutlier = true;
        }
    if (!anyOutlier)
        return;

    robustCoefficients.resize(toSize(p));
    if (ArModel::fitCovariance(data, fitLength, exclude, p, robustCoefficients.data()))
        std::copy(robustCoefficients.begin(), robustCoefficients.end(), coefficients.begin());
}

int ClickDetector::detectAndRepair(float* x, int length, int blockBegin, int blockEnd,
                                   const ClickRepairOptions& options, std::vector<ClickRegion>& repaired)
{
    const auto firstNew = repaired.size();
    int newlyRepaired = 0;

    for (int pass = 0; pass < std::max(1, options.passes); ++pass)
    {
        found.clear();
        detect(x, length, blockBegin, length, found);

        for (const auto& region : found)
        {
            if (region.start >= blockEnd)
                break;
            const int start = std::max(region.start, blockBegin);
            const int stop = region.end;
            if (stop <= start)
                continue;

            if (options.preserveTransients && looksLikeOnset(x, length, start, stop, options.onsetSpan))
                continue;

            const int gap = stop - start;
            const int order = gap <= options.shortGap
                                  ? std::clamp(2 * gap + 8, options.shortOrderMin, options.shortOrderMax)
                                  : options.longOrder;
            const int context = std::max(options.minContext, 4 * order);
            bool fellBack = false;
            if (!ArModel::repairGap(x, length, start, stop, order, context, &fellBack))
                continue;
            if (fellBack)
                ++numFallbacks;

            // A region a later pass finds again (an imperfect first repair) is the same click.
            bool seen = false;
            for (auto k = firstNew; k < repaired.size(); ++k)
                if (repaired[k].start < stop && start < repaired[k].end)
                    seen = true;
            if (!seen)
            {
                repaired.push_back({start, stop});
                ++newlyRepaired;
            }
        }
    }
    return newlyRepaired;
}

bool ClickDetector::looksLikeOnset(const float* x, int length, int start, int end, int span) noexcept
{
    const int preStart = std::max(0, start - span);
    const int postEnd = std::min(length, end + span);
    if (start - preStart < span / 2 || postEnd - end < span / 2)
        return false;

    double pre = 0.0, post = 0.0;
    for (int i = preStart; i < start; ++i)
        pre += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    for (int i = end; i < postEnd; ++i)
        post += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    pre /= static_cast<double>(start - preStart);
    post /= static_cast<double>(postEnd - end);

    // About +8 dB that persists after the event: something started, it wasn't a click.
    return post > 6.0 * pre + 1.0e-10;
}

} // namespace gedit::dsp
