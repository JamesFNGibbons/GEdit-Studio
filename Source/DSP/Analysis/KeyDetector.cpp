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

#include "DSP/Analysis/KeyDetector.h"

#include "DSP/Analysis/FeatureExtractor.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp::analysis
{

namespace
{

using Profile = std::array<double, 12>;

constexpr Profile kkMajor = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr Profile kkMinor = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
constexpr Profile temperleyMajor = {5.0, 2.0, 3.5, 2.0, 4.5, 4.0, 2.0, 4.5, 2.0, 3.5, 1.5, 4.0};
constexpr Profile temperleyMinor = {5.0, 2.0, 3.5, 4.5, 2.0, 4.0, 2.0, 4.5, 3.5, 2.0, 1.5, 4.0};

/** Pearson correlation of `chroma` with `profile` transposed to `tonic`. */
double correlate(const std::array<double, 12>& chroma, const Profile& profile, int tonic) noexcept
{
    double meanChroma = 0.0, meanProfile = 0.0;
    for (size_t i = 0; i < 12; ++i)
    {
        meanChroma += chroma[i];
        meanProfile += profile[i];
    }
    meanChroma /= 12.0;
    meanProfile /= 12.0;

    double covariance = 0.0, varianceChroma = 0.0, varianceProfile = 0.0;
    for (size_t pc = 0; pc < 12; ++pc)
    {
        const auto c = chroma[pc] - meanChroma;
        const auto p = profile[static_cast<size_t>((static_cast<int>(pc) - tonic + 12) % 12)] - meanProfile;
        covariance += c * p;
        varianceChroma += c * c;
        varianceProfile += p * p;
    }
    const auto denominator = std::sqrt(varianceChroma * varianceProfile);
    return denominator > 0.0 ? covariance / denominator : 0.0;
}

} // namespace

KeyEstimate KeyDetector::detect(const AnalysisFeatures& features) const
{
    if (features.isSilent || features.chromaFrames <= 0)
        return {};
    return detect(features.chroma);
}

KeyEstimate KeyDetector::detect(const std::array<double, 12>& chroma) const
{
    KeyEstimate estimate;

    double total = 0.0, peak = 0.0;
    for (auto value : chroma)
    {
        total += value;
        peak = std::max(peak, value);
    }
    // Nothing tonal: silence, or a profile so flat no pitch class stands out.
    if (!(total > 1.0e-9) || peak < 1.05 * total / 12.0)
        return estimate;

    const auto& major = profile == KeyProfile::temperley ? temperleyMajor : kkMajor;
    const auto& minor = profile == KeyProfile::temperley ? temperleyMinor : kkMinor;
    for (int tonic = 0; tonic < 12; ++tonic)
    {
        estimate.correlations[static_cast<size_t>(tonic)] = correlate(chroma, major, tonic);
        estimate.correlations[static_cast<size_t>(tonic + 12)] = correlate(chroma, minor, tonic);
    }

    auto ranked = estimate.correlations;
    std::sort(ranked.begin(), ranked.end(), std::greater<>());
    const auto best = static_cast<int>(std::distance(
        estimate.correlations.begin(), std::max_element(estimate.correlations.begin(), estimate.correlations.end())));

    estimate.key = MusicalKey{best % 12, best >= 12};
    estimate.confidence = std::clamp(ranked[0], 0.0, 1.0) * std::clamp((ranked[0] - ranked[1]) * 5.0, 0.0, 1.0);
    estimate.valid = ranked[0] > 0.0;
    return estimate;
}

} // namespace gedit::dsp::analysis
