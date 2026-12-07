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

#include "DSP/Analysis/BeatTracker.h"

#include "DSP/Analysis/FeatureExtractor.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp::analysis
{

namespace
{

constexpr double accentWindowSeconds = 0.12; // level measured over this long after each beat (at most half a beat)
constexpr double startToleranceBeats = 0.25; // a downbeat this close before the first sound still counts as bar 1
constexpr double negativeToleranceSeconds = 0.03;
constexpr double audibleRatio = 1.0e-3; // -30 dB relative to the track's reference level

long long positiveModulo(long long value, long long modulus) noexcept
{
    return ((value % modulus) + modulus) % modulus;
}

/** Beat phase in seconds, 0..period: the peak of the attack envelope folded over the beat period. */
double findBeatPhase(const AnalysisFeatures& features, double period)
{
    const auto blockSeconds = 1.0 / features.blockRate;
    const auto bins = static_cast<size_t>(std::max(16.0, std::round(2.0 * period / blockSeconds)));
    std::vector<double> histogram(bins, 0.0);

    for (size_t j = 0; j < features.attack.size(); ++j)
    {
        const auto value = static_cast<double>(features.attack[j]);
        if (value <= 0.0)
            continue;
        const auto position =
            std::fmod(features.blockTime(static_cast<double>(j)), period) / period * static_cast<double>(bins);
        const auto index = std::min(static_cast<size_t>(position), bins - 1);
        const auto frac = position - static_cast<double>(index);
        histogram[index] += value * (1.0 - frac);
        histogram[(index + 1) % bins] += value * frac;
    }

    // Light circular smoothing so the peak is found on a smooth curve.
    std::vector<double> smoothed(bins, 0.0);
    constexpr double kernel[] = {1.0, 4.0, 6.0, 4.0, 1.0};
    for (size_t i = 0; i < bins; ++i)
        for (size_t k = 0; k < 5; ++k)
            smoothed[i] += kernel[k] * histogram[(i + bins + k - 2) % bins] / 16.0;

    const auto peak =
        static_cast<size_t>(std::distance(smoothed.begin(), std::max_element(smoothed.begin(), smoothed.end())));
    const auto left = smoothed[(peak + bins - 1) % bins];
    const auto centre = smoothed[peak];
    const auto right = smoothed[(peak + 1) % bins];
    const auto denominator = left - 2.0 * centre + right;
    const auto offset =
        std::abs(denominator) > 1.0e-15 ? std::clamp(0.5 * (left - right) / denominator, -0.5, 0.5) : 0.0;

    const auto phase = (static_cast<double>(peak) + offset) / static_cast<double>(bins) * period;
    return std::fmod(phase + period, period);
}

/** Mean of `values` over the blocks covering [start, end) seconds. */
double meanOver(const std::vector<float>& values, double blockRate, double start, double end) noexcept
{
    const auto first = static_cast<size_t>(std::max(0.0, std::floor(start * blockRate)));
    const auto last = std::min(values.size(), static_cast<size_t>(std::max(0.0, std::ceil(end * blockRate))));
    if (last <= first)
        return 0.0;
    double sum = 0.0;
    for (auto j = first; j < last; ++j)
        sum += static_cast<double>(values[j]);
    return sum / static_cast<double>(last - first);
}

} // namespace

BeatGridEstimate BeatTracker::track(const AnalysisFeatures& features, double bpm) const
{
    BeatGridEstimate estimate;
    if (!(bpm > 0.0) || features.isSilent || features.attack.empty() || !(features.blockRate > 0.0))
        return estimate;

    const auto period = 60.0 / bpm;
    const auto beatsPerBar = static_cast<long long>(std::max(1, options.beatsPerBar));
    const auto phase = findBeatPhase(features, period);
    const auto duration = features.durationSeconds;
    const auto beatCount = static_cast<long long>(std::floor((duration - phase) / period)) + 1;

    // Score each position in the bar by how loud (bass and overall) the beats there are.
    const auto window = std::min(accentWindowSeconds, period / 2.0);
    const auto audible = static_cast<double>(features.referenceEnergy) * audibleRatio;
    std::vector<double> lowLevels, fullLevels;
    std::vector<long long> indices;
    for (long long n = 0; n < beatCount; ++n)
    {
        const auto time = phase + static_cast<double>(n) * period;
        const auto full = meanOver(features.blockEnergy, features.blockRate, time, time + window);
        if (full <= audible)
            continue;
        indices.push_back(n);
        fullLevels.push_back(std::sqrt(full));
        lowLevels.push_back(std::sqrt(meanOver(features.lowBandEnergy, features.blockRate, time, time + window)));
    }

    std::vector<double> scores(static_cast<size_t>(beatsPerBar), 0.0);
    std::vector<int> counts(static_cast<size_t>(beatsPerBar), 0);
    if (!indices.empty())
    {
        const auto mean = [](const std::vector<double>& v)
        {
            double sum = 0.0;
            for (auto x : v)
                sum += x;
            return sum / static_cast<double>(v.size());
        };
        const auto meanLow = mean(lowLevels), meanFull = mean(fullLevels);

        for (size_t i = 0; i < indices.size(); ++i)
        {
            auto value = 0.5 * fullLevels[i] / meanFull;
            if (meanLow > 1.0e-6)
                value += lowLevels[i] / meanLow;
            const auto slot = static_cast<size_t>(positiveModulo(indices[i], beatsPerBar));
            scores[slot] += value;
            ++counts[slot];
        }
        for (size_t k = 0; k < scores.size(); ++k)
            if (counts[k] > 0)
                scores[k] /= counts[k];
    }

    auto ranked = scores;
    std::sort(ranked.begin(), ranked.end(), std::greater<>());
    const auto contrast = ranked.size() > 1 && ranked[0] > 0.0 ? (ranked[0] - ranked[1]) / ranked[0] : 0.0;

    const auto start = features.audibleStartSeconds;
    long long downbeatSlot = 0;
    if (beatsPerBar > 1 && contrast >= options.accentThreshold)
    {
        downbeatSlot =
            static_cast<long long>(std::distance(scores.begin(), std::max_element(scores.begin(), scores.end())));
        estimate.downbeatFromAccents = true;
    }
    else
    {
        // No clear accent: bar 1 starts with the first beat that has sound.
        const auto firstSounding =
            static_cast<long long>(std::ceil((start - startToleranceBeats * period - phase) / period));
        downbeatSlot = positiveModulo(firstSounding, beatsPerBar);
    }

    const auto earliest = std::max(start - startToleranceBeats * period, -negativeToleranceSeconds);
    auto n = static_cast<long long>(std::ceil((earliest - phase) / period));
    n += positiveModulo(downbeatSlot - n, beatsPerBar);

    estimate.firstDownbeatSeconds = phase + static_cast<double>(n) * period;
    estimate.beatPeriodSeconds = period;
    estimate.downbeatConfidence = std::clamp(contrast / 0.25, 0.0, 1.0);

    estimate.beatTimes.reserve(static_cast<size_t>(std::max(0LL, beatCount)));
    for (long long i = 0; i < beatCount; ++i)
        estimate.beatTimes.push_back(phase + static_cast<double>(i) * period);
    return estimate;
}

} // namespace gedit::dsp::analysis
