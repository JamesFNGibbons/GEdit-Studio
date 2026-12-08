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

#include "DSP/Analysis/BeatFollower.h"

#include "DSP/Analysis/BeatTracker.h"
#include "DSP/Analysis/FeatureExtractor.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

namespace gedit::dsp::analysis
{

namespace
{
constexpr double firstSearchBeats = 0.45; // the first beat: the strongest attack within this of the grid's
constexpr double searchBeats = 0.2;       // later beats: within this of where the last one predicts
constexpr double preferenceBeats = 0.08;  // how strongly the prediction is preferred (a Gaussian's width)
constexpr double periodFollow = 0.25;     // how quickly the beat length follows what is found
constexpr double maxPeriodChange = 0.15;  // a beat further than this from the period is not tempo drift
constexpr double attackFloor = 0.15;      // of a strong attack: weaker ones are not beats
constexpr double transientFloor = 0.1;    // of a strong attack: weaker ones are not transients
constexpr double transientContrast = 2.0; // a transient stands this far above the attack level around it
constexpr double transientSurroundSeconds = 0.25;
constexpr double minTransientGapSeconds = 0.05;

/** A strong attack: the 90th percentile of the envelope's non-zero values (0 if there are none). */
double strongAttack(const std::vector<float>& attack)
{
    std::vector<float> positive;
    positive.reserve(attack.size());
    for (const auto v : attack)
        if (v > 0.0f)
            positive.push_back(v);
    if (positive.empty())
        return 0.0;
    const auto at = positive.begin() + static_cast<std::ptrdiff_t>(positive.size() * 9 / 10);
    std::nth_element(positive.begin(), at, positive.end());
    return static_cast<double>(*at);
}

/** The peak at block `j`, refined between blocks by a parabola through it and its neighbours. */
double refinedPeak(const std::vector<float>& values, std::size_t j) noexcept
{
    if (j == 0 || j + 1 >= values.size())
        return static_cast<double>(j);
    const auto left = static_cast<double>(values[j - 1]);
    const auto centre = static_cast<double>(values[j]);
    const auto right = static_cast<double>(values[j + 1]);
    const auto curvature = left - 2.0 * centre + right;
    const auto offset = std::abs(curvature) > 1.0e-15 ? std::clamp(0.5 * (left - right) / curvature, -0.5, 0.5) : 0.0;
    return static_cast<double>(j) + offset;
}

/** The block with the strongest attack within `halfWidth` seconds of `expected`, each weighted by how
    close it is (no weighting with `preference` 0); or -1 if none reaches `threshold`. */
long long strongestNear(const AnalysisFeatures& features, double expected, double halfWidth, double preference,
                        double threshold) noexcept
{
    const auto& attack = features.attack;
    const auto rate = features.blockRate;
    const auto last = static_cast<long long>(attack.size()) - 1;
    const auto from = std::max(0LL, static_cast<long long>(std::floor((expected - halfWidth) * rate)));
    const auto to = std::min(last, static_cast<long long>(std::ceil((expected + halfWidth) * rate)));

    long long best = -1;
    double bestScore = 0.0;
    for (auto j = from; j <= to; ++j)
    {
        const auto value = static_cast<double>(attack[static_cast<std::size_t>(j)]);
        if (value < threshold)
            continue;
        auto score = value;
        if (preference > 0.0)
        {
            const auto distance = (static_cast<double>(j) / rate - expected) / preference;
            score *= std::exp(-0.5 * distance * distance);
        }
        if (score > bestScore)
        {
            bestScore = score;
            best = j;
        }
    }
    return best;
}
} // namespace

std::vector<double> BeatFollower::followBeats(const AnalysisFeatures& features, const BeatGridEstimate& grid)
{
    if (!grid.isValid() || features.attack.empty() || !(features.blockRate > 0.0))
        return {};
    const auto threshold = attackFloor * strongAttack(features.attack);
    if (!(threshold > 0.0))
        return {};

    auto period = grid.beatPeriodSeconds;
    const auto rate = features.blockRate;

    // The grid's first beat where the music starts.
    const auto start = features.audibleStartSeconds - 0.25 * period;
    const auto first = std::lower_bound(grid.beatTimes.begin(), grid.beatTimes.end(), start);
    auto expected = first != grid.beatTimes.end() ? *first : grid.firstDownbeatSeconds;

    std::vector<double> beats;
    beats.reserve(static_cast<std::size_t>(std::max(0.0, features.durationSeconds / period)) + 1);
    while (expected < features.durationSeconds)
    {
        const bool searching = beats.empty();
        const auto block =
            searching ? strongestNear(features, expected, firstSearchBeats * period, 0.0, threshold)
                      : strongestNear(features, expected, searchBeats * period, preferenceBeats * period, threshold);
        if (block < 0)
        {
            expected += period; // nothing clear here: no beat, and the count carries on
            continue;
        }

        const auto time = refinedPeak(features.attack, static_cast<std::size_t>(block)) / rate;
        if (!beats.empty())
        {
            // The beat length follows the drift; a gap of several beats (a break) counts as several.
            const auto gap = time - beats.back();
            const auto steps = std::max(1.0, std::round(gap / period));
            const auto found = gap / steps;
            if (std::abs(found - period) < maxPeriodChange * period)
                period += periodFollow * (found - period);
        }
        beats.push_back(time);
        expected = time + period;
    }
    return beats;
}

std::vector<double> BeatFollower::findTransients(const AnalysisFeatures& features)
{
    const auto& attack = features.attack;
    const auto rate = features.blockRate;
    if (attack.size() < 3 || !(rate > 0.0))
        return {};
    const auto threshold = transientFloor * strongAttack(attack);
    if (!(threshold > 0.0))
        return {};

    // Running sums, for the mean attack level around each block.
    std::vector<double> sums(attack.size() + 1, 0.0);
    for (std::size_t j = 0; j < attack.size(); ++j)
        sums[j + 1] = sums[j] + static_cast<double>(attack[j]);
    const auto surround = static_cast<std::size_t>(std::ceil(transientSurroundSeconds * rate));

    std::vector<double> transients;
    double lastValue = 0.0;
    for (std::size_t j = 1; j + 1 < attack.size(); ++j)
    {
        const auto value = static_cast<double>(attack[j]);
        if (value < threshold || attack[j] < attack[j - 1] || attack[j] <= attack[j + 1])
            continue;
        const auto from = j > surround ? j - surround : 0;
        const auto to = std::min(attack.size(), j + surround + 1);
        const auto mean = (sums[to] - sums[from]) / static_cast<double>(to - from);
        if (value < transientContrast * mean)
            continue;

        const auto time = refinedPeak(attack, j) / rate;
        if (!transients.empty() && time - transients.back() < minTransientGapSeconds)
        {
            if (value > lastValue) // the stronger of two close peaks
            {
                transients.back() = time;
                lastValue = value;
            }
            continue;
        }
        transients.push_back(time);
        lastValue = value;
    }
    return transients;
}

} // namespace gedit::dsp::analysis
