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

#include "DSP/Analysis/TempoDetector.h"

#include "DSP/Analysis/FeatureExtractor.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp::analysis
{

namespace
{

constexpr int combBeats = 4;            // the comb scores lags of 1..4 beats
constexpr double gridStepBpm = 0.05;    // resolution of the coarse tempo scan
constexpr double minOnsetSeconds = 4.0; // less audio than this gives no tempo
constexpr double absoluteMinBpm = 20.0;
constexpr double priorWidthOctaves = 1.0;
constexpr int refineHarmonics = 4;
constexpr double firstRefineSeconds = 60.0;

bool cancelled(const std::atomic<bool>* flag) noexcept
{
    return flag != nullptr && flag->load(std::memory_order_relaxed);
}

/** Flux minus its local mean (about 0.5 s), half-wave rectified, then with the global mean removed. */
std::vector<double> prepareOnsets(const std::vector<float>& flux, double frameRate)
{
    const auto count = flux.size();
    const auto half = static_cast<size_t>(std::max(1.0, std::round(0.25 * frameRate)));

    std::vector<double> prefix(count + 1, 0.0);
    for (size_t i = 0; i < count; ++i)
        prefix[i + 1] = prefix[i] + static_cast<double>(flux[i]);

    std::vector<double> onsets(count);
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        const auto lo = i > half ? i - half : 0;
        const auto hi = std::min(count, i + half + 1);
        const auto localMean = (prefix[hi] - prefix[lo]) / static_cast<double>(hi - lo);
        onsets[i] = std::max(0.0, static_cast<double>(flux[i]) - localMean);
        sum += onsets[i];
    }

    const auto mean = sum / static_cast<double>(count);
    for (auto& value : onsets)
        value -= mean;
    return onsets;
}

/** Autocorrelation for lags 0..maxLag, unbiased and normalised so lag 0 is 1. Empty if flat or cancelled. */
std::vector<double> autocorrelation(const std::vector<double>& x, size_t maxLag, const std::atomic<bool>* shouldCancel)
{
    const auto count = x.size();
    maxLag = std::min(maxLag, count - 1);

    std::vector<double> r(maxLag + 1, 0.0);
    for (size_t lag = 0; lag <= maxLag; ++lag)
    {
        if ((lag & 31) == 0 && cancelled(shouldCancel))
            return {};

        double sum = 0.0;
        const auto* a = x.data();
        const auto* b = x.data() + lag;
        const auto n = count - lag;
        for (size_t i = 0; i < n; ++i)
            sum += a[i] * b[i];
        r[lag] = sum / static_cast<double>(n);
    }

    if (!(r[0] > 1.0e-12))
        return {};

    const auto zero = r[0];
    for (auto& value : r)
        value /= zero;
    return r;
}

double interpolate(const std::vector<double>& r, double lag) noexcept
{
    if (lag < 0.0)
        return 0.0;
    const auto index = static_cast<size_t>(lag);
    if (index + 1 >= r.size())
        return 0.0;
    const auto frac = lag - static_cast<double>(index);
    return r[index] + (r[index + 1] - r[index]) * frac;
}

/** Mean autocorrelation at 1..combBeats beat periods. */
double combScore(const std::vector<double>& r, double beatLag) noexcept
{
    double sum = 0.0;
    for (int k = 1; k <= combBeats; ++k)
        sum += interpolate(r, beatLag * k);
    return sum / combBeats;
}

/** Offset (in grid steps, -0.5..0.5) of a parabola's vertex through three equally spaced values. */
double parabolicOffset(double left, double centre, double right) noexcept
{
    const auto denominator = left - 2.0 * centre + right;
    if (!(std::abs(denominator) > 1.0e-15))
        return 0.0;
    return std::clamp(0.5 * (left - right) / denominator, -0.5, 0.5);
}

struct Peak
{
    double bpm;
    double score;
};

/** Sum over harmonics of the Fourier magnitude of `values` at multiples of the beat frequency. */
double harmonicMagnitude(const float* values, size_t count, double blockSeconds, double bpm)
{
    const auto beatsPerBlock = blockSeconds * bpm / 60.0;
    double total = 0.0;

    for (int h = 1; h <= refineHarmonics; ++h)
    {
        const auto angle = -juce::MathConstants<double>::twoPi * beatsPerBlock * h;
        const auto stepRe = std::cos(angle), stepIm = std::sin(angle);
        double re = 1.0, im = 0.0, sumRe = 0.0, sumIm = 0.0;

        for (size_t j = 0; j < count; ++j)
        {
            const auto v = static_cast<double>(values[j]);
            sumRe += v * re;
            sumIm += v * im;
            const auto nextRe = re * stepRe - im * stepIm;
            im = re * stepIm + im * stepRe;
            re = nextRe;

            if ((j & 1023) == 1023) // keep the rotating phasor on the unit circle
            {
                const auto norm = std::sqrt(re * re + im * im);
                re /= norm;
                im /= norm;
            }
        }
        total += std::sqrt(sumRe * sumRe + sumIm * sumIm);
    }
    return total;
}

} // namespace

double TempoDetector::refineBpm(const AnalysisFeatures& features, double approximateBpm,
                                const std::atomic<bool>* shouldCancel)
{
    const auto& attack = features.attack;
    if (!(approximateBpm > 0.0) || !(features.blockRate > 0.0))
        return approximateBpm;

    const auto start = std::min(attack.size(), static_cast<size_t>(features.audibleStartSeconds * features.blockRate));
    const auto available = attack.size() - start;
    if (static_cast<double>(available) < minOnsetSeconds * features.blockRate)
        return approximateBpm;

    const auto blockSeconds = 1.0 / features.blockRate;
    auto bpm = approximateBpm;
    auto span = approximateBpm * 0.01;
    auto segment = std::min(available, static_cast<size_t>(firstRefineSeconds * features.blockRate));

    // Coarse to fine: a short segment locates the peak roughly, longer ones narrow it down. The main lobe of the
    // highest harmonic is 60 / (harmonics * seconds) BPM wide, so the search step shrinks as the segment grows.
    for (;;)
    {
        const auto seconds = static_cast<double>(segment) * blockSeconds;
        const auto lobe = 60.0 / (refineHarmonics * seconds);
        const auto step = lobe / 4.0;
        const auto steps = std::clamp(static_cast<int>(std::ceil(span / step)), 2, 200);

        std::vector<double> values;
        values.reserve(static_cast<size_t>(2 * steps + 1));
        for (int i = -steps; i <= steps; ++i)
        {
            if (cancelled(shouldCancel))
                return approximateBpm;
            values.push_back(harmonicMagnitude(attack.data() + start, segment, blockSeconds, bpm + i * step));
        }

        const auto best =
            static_cast<size_t>(std::distance(values.begin(), std::max_element(values.begin(), values.end())));
        auto offset = 0.0;
        if (best > 0 && best + 1 < values.size())
            offset = parabolicOffset(values[best - 1], values[best], values[best + 1]);
        bpm += (static_cast<double>(best) - steps + offset) * step;

        if (segment == available)
            break;
        span = lobe;
        segment = std::min(available, segment * 4);
    }
    return bpm;
}

TempoEstimate TempoDetector::detect(const AnalysisFeatures& features, const std::atomic<bool>* shouldCancel) const
{
    TempoEstimate estimate;
    const auto frameRate = features.fluxFrameRate;
    const auto& flux = features.spectralFlux;
    if (features.isSilent || !(frameRate > 0.0) || static_cast<double>(flux.size()) < minOnsetSeconds * frameRate)
        return estimate;

    const auto minBpm = std::max(absoluteMinBpm, std::min(options.minBpm, options.maxBpm));
    const auto maxBpm = std::max(minBpm + 1.0, options.maxBpm);
    const auto scanMin = std::max(absoluteMinBpm, minBpm / 2.0);
    const auto scanMax = maxBpm * 2.0;
    const auto lagOf = [frameRate](double bpm) { return 60.0 * frameRate / bpm; };

    const auto onsets = prepareOnsets(flux, frameRate);
    const auto r =
        autocorrelation(onsets, static_cast<size_t>(std::ceil(lagOf(scanMin) * combBeats)) + 2, shouldCancel);
    if (r.empty())
        return estimate;

    // Comb score on a fine BPM grid, then its local maxima.
    const auto gridSize = static_cast<size_t>((scanMax - scanMin) / gridStepBpm) + 1;
    const auto gridBpm = [scanMin](size_t i) { return scanMin + static_cast<double>(i) * gridStepBpm; };
    std::vector<double> scores(gridSize);
    for (size_t i = 0; i < gridSize; ++i)
        scores[i] = combScore(r, lagOf(gridBpm(i)));

    std::vector<Peak> peaks;
    for (size_t i = 1; i + 1 < gridSize; ++i)
        if (scores[i] > 0.0 && scores[i] > scores[i - 1] && scores[i] >= scores[i + 1])
            peaks.push_back(
                {gridBpm(i) + parabolicOffset(scores[i - 1], scores[i], scores[i + 1]) * gridStepBpm, scores[i]});
    if (peaks.empty())
        return estimate;

    const auto prior = [this](double bpm)
    {
        const auto octaves = std::log2(bpm / options.preferredBpm) / priorWidthOctaves;
        return std::exp(-0.5 * octaves * octaves);
    };

    // Strongest in-range peak, weighted towards the preferred tempo to settle octave ties.
    const Peak* chosen = nullptr;
    for (const auto& peak : peaks)
        if (peak.bpm >= minBpm && peak.bpm <= maxBpm &&
            (chosen == nullptr || peak.score * prior(peak.bpm) > chosen->score * prior(chosen->bpm)))
            chosen = &peak;

    auto bpm = 0.0;
    if (chosen != nullptr)
    {
        bpm = chosen->bpm;
    }
    else
    {
        // Nothing in range: fold the strongest peak in by octaves.
        bpm = std::max_element(peaks.begin(), peaks.end(), [](auto& a, auto& b) { return a.score < b.score; })->bpm;
        while (bpm > maxBpm && bpm / 2.0 >= minBpm * 0.999)
            bpm /= 2.0;
        while (bpm < minBpm && bpm * 2.0 <= maxBpm * 1.001)
            bpm *= 2.0;
    }

    // Prefer the faster octave while its pulse is about as strong: every beat is accented, so it is the beat.
    while (bpm * 2.0 <= maxBpm)
    {
        const auto lag = lagOf(bpm);
        const auto slow = interpolate(r, lag);
        const auto fast = interpolate(r, lag / 2.0);
        if (!(slow > 0.0) || fast < options.doubleTempoThreshold * slow)
            break;
        bpm *= 2.0;
    }

    if (cancelled(shouldCancel))
        return estimate;

    bpm = refineBpm(features, bpm, shouldCancel);
    if (cancelled(shouldCancel))
        return estimate;

    estimate.bpm = bpm;
    estimate.confidence = std::clamp(combScore(r, lagOf(bpm)), 0.0, 1.0);

    // Candidates: the estimate first.
    const auto maxScore =
        std::max_element(peaks.begin(), peaks.end(), [](auto& a, auto& b) { return a.score < b.score; })->score;
    const auto scoreAt = [&](double value) { return std::clamp(combScore(r, lagOf(value)) / maxScore, 0.0, 1.0); };
    estimate.candidates.push_back({bpm, scoreAt(bpm)});

    // Half and double tempo come next, so the UI can always offer them.
    std::vector<TempoCandidate> others;
    for (const auto ratio : {0.5, 2.0})
        if (bpm * ratio >= absoluteMinBpm)
            others.push_back({bpm * ratio, scoreAt(bpm * ratio)});
    std::sort(others.begin(), others.end(), [](auto& a, auto& b) { return a.score > b.score; });

    std::sort(peaks.begin(), peaks.end(), [](auto& a, auto& b) { return a.score > b.score; });
    for (const auto& peak : peaks)
    {
        auto value = peak.bpm;
        for (const auto ratio : {1.5, 2.0 / 3.0, 3.0, 1.0 / 3.0, 4.0, 0.25})
            if (std::abs(value / (bpm * ratio) - 1.0) < 0.015)
                value = bpm * ratio;
        others.push_back({value, std::clamp(peak.score / maxScore, 0.0, 1.0)});
    }

    for (const auto& candidate : others)
    {
        if (static_cast<int>(estimate.candidates.size()) >= std::max(1, options.maxCandidates))
            break;
        const auto duplicate = std::any_of(estimate.candidates.begin(), estimate.candidates.end(),
                                           [&](auto& c) { return std::abs(c.bpm / candidate.bpm - 1.0) < 0.015; });
        if (!duplicate)
            estimate.candidates.push_back(candidate);
    }
    return estimate;
}

} // namespace gedit::dsp::analysis
