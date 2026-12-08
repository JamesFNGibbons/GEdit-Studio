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

#include "DSP/Restoration/Dehummer.h"

#include "DSP/Restoration/RestorationMath.h"
#include "DSP/Spectral/Stft.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace gedit::dsp
{

using restoration::toSize;

namespace
{

double clampStrength(float strength) { return static_cast<double>(juce::jlimit(0.0f, 1.0f, strength)); }

/** The analysis looks at hum up to here (the highest notch sits below 990 Hz). */
constexpr double analysisTopHz = 1200.0;
/** Score a family needs to count as hum when it is detected automatically. */
constexpr double minimumScore = 10.0;
/** Score at which the automatically detected family is locked for the rest of the stream. */
constexpr double lockScore = 20.0;
/** Prominence over the surrounding spectrum for a harmonic to count as a clear hum line. */
constexpr double strongHarmonicDb = 12.0;

} // namespace

HumEstimate Dehummer::analyseSpectrum(const double* power, int numBins, double binHz, double nominal, int maxHarmonics,
                                      double maxFrequency)
{
    HumEstimate estimate;
    if (numBins < 16 || !(binHz > 0.0))
        return estimate;

    double mean = 0.0;
    for (int i = 0; i < numBins; ++i)
        mean += power[i];
    mean /= static_cast<double>(numBins);
    const auto epsilon = 1.0e-12 * mean + 1.0e-30;
    const auto topHz = binHz * (numBins - 1);

    const auto binOf = [binHz](double frequency) { return static_cast<int>(std::lround(frequency / binHz)); };

    // The strongest bin in [low, high], but only if it is a true local peak inside the range: a
    // maximum on the range's edge is the skirt of something outside it (a nearby musical partial),
    // not a line at this frequency.
    const auto peakIn = [&](double low, double high, int& bestBin)
    {
        const int first = std::max(1, binOf(low));
        const int last = std::min(numBins - 2, binOf(high));
        bestBin = -1;
        double best = 0.0;
        for (int i = first; i <= last; ++i)
            if (bestBin < 0 || power[i] > best)
            {
                best = power[i];
                bestBin = i;
            }
        if (bestBin <= first || bestBin >= last || !(power[bestBin] > power[bestBin - 1]) ||
            !(power[bestBin] >= power[bestBin + 1]))
        {
            bestBin = -1;
            return 0.0;
        }
        // It must also beat everything just outside the range. A window sidelobe of a louder
        // partial nearby can be a local peak inside the range, but sidelobes shrink away from
        // their source, so a bigger one (or the main lobe) then sits in this guard band.
        const int guard = std::max(2, binOf(std::max(2.0, 8.0 * binHz)));
        for (int i = std::max(1, first - guard); i <= std::min(numBins - 1, last + guard); ++i)
            if (power[i] > best)
            {
                bestBin = -1;
                return 0.0;
            }
        return best;
    };

    std::vector<double> neighbours;
    const auto floorAround = [&](double frequency, double inner, double outer)
    {
        neighbours.clear();
        for (int i = std::max(1, binOf(frequency - outer)); i <= std::min(numBins - 1, binOf(frequency - inner)); ++i)
            neighbours.push_back(power[i]);
        for (int i = std::max(1, binOf(frequency + inner)); i <= std::min(numBins - 1, binOf(frequency + outer)); ++i)
            neighbours.push_back(power[i]);
        return restoration::medianOf(neighbours);
    };

    const auto prominence = [&](double frequency, double search, int& bin)
    {
        const auto peak = peakIn(frequency - search, frequency + search, bin);
        if (bin < 0)
            return 0.0;
        const auto floorPower = floorAround(frequency, search + 2.0, search + 10.0);
        return 10.0 * std::log10((peak + epsilon) / (floorPower + epsilon));
    };

    const auto searchWidth = [binHz](int k, double base) { return std::min(1.2 * k + 2.0 * binHz, 0.4 * base); };

    double candidates[2] = {50.0, 60.0};
    int numCandidates = 2;
    if (nominal > 0.0)
    {
        candidates[0] = nominal;
        numCandidates = 1;
    }

    // A family counts as hum only when at least two of its first six harmonics stand clearly
    // (strongHarmonicDb) out of the spectrum around them.
    double bestBase = 0.0, bestScore = -1.0;
    int bestStrong = 0;
    for (int c = 0; c < numCandidates; ++c)
    {
        const auto base = candidates[c];
        double score = 0.0;
        int strong = 0;
        for (int k = 1; k <= 6; ++k)
        {
            if (k * base + searchWidth(k, base) + 12.0 >= topHz)
                break;
            int bin = 0;
            const auto prom = prominence(k * base, searchWidth(k, base), bin);
            score += std::max(0.0, prom - 6.0);
            if (prom >= strongHarmonicDb)
                ++strong;
        }
        if (score > bestScore)
        {
            bestScore = score;
            bestBase = base;
            bestStrong = strong;
        }
    }

    estimate.score = std::max(0.0, bestScore);
    if (nominal <= 0.0 && (bestScore < minimumScore || bestStrong < 2))
        return estimate;
    estimate.baseFrequency = bestBase;

    // The fundamental from the interpolated peaks of the clear harmonics (parabolic interpolation
    // of the log power around each peak; bin n sits at n * binHz). Each harmonic gives an estimate
    // f_k / k; those more than 0.15 Hz from the median are dropped, and the rest are averaged with
    // the higher harmonics (which pin the fundamental down more finely) weighing more.
    std::vector<std::pair<double, double>> estimates; // (fundamental, weight)
    for (int k = 1; k <= 6; ++k)
    {
        const auto search = searchWidth(k, bestBase);
        if (k * bestBase + search + 12.0 >= topHz)
            break;
        int bin = 0;
        const auto prom = prominence(k * bestBase, search, bin);
        if (prom < strongHarmonicDb || bin < 1 || bin > numBins - 2)
            continue;
        const auto left = std::log(power[bin - 1] + epsilon);
        const auto centre = std::log(power[bin] + epsilon);
        const auto right = std::log(power[bin + 1] + epsilon);
        const auto curvature = left - 2.0 * centre + right;
        const auto offset = curvature < 0.0 ? std::clamp(0.5 * (left - right) / curvature, -0.5, 0.5) : 0.0;
        const auto frequency = (bin + offset) * binHz;
        estimates.emplace_back(frequency / k, k * std::min(prom - strongHarmonicDb + 1.0, 30.0));
    }

    estimate.fundamental = bestBase;
    if (!estimates.empty())
    {
        std::vector<double> values;
        for (const auto& e : estimates)
            values.push_back(e.first);
        const auto median = restoration::medianOf(values);
        double weightedSum = 0.0, weightSum = 0.0;
        for (const auto& e : estimates)
            if (std::abs(e.first - median) <= 0.15)
            {
                weightedSum += e.second * e.first;
                weightSum += e.second;
            }
        if (weightSum > 0.0)
            estimate.fundamental = std::clamp(weightedSum / weightSum, bestBase - 1.2, bestBase + 1.2);
    }

    const int harmonics = std::min(maxHarmonics, HumEstimate::maxHarmonics);
    for (int k = 1; k <= harmonics; ++k)
    {
        const auto frequency = k * estimate.fundamental;
        if (frequency > maxFrequency || frequency + 12.0 >= topHz)
            break;
        int bin = 0;
        const auto search = std::max(2.0 * binHz, 0.3 + 0.02 * k);
        const auto prom = prominence(frequency, search, bin);
        estimate.prominenceDb[toSize(k - 1)] = prom;
        double sum = 0.0;
        if (bin >= 0)
            for (int i = std::max(0, bin - 4); i <= std::min(numBins - 1, bin + 4); ++i)
                sum += power[i];
        estimate.power[toSize(k - 1)] = sum;
    }
    return estimate;
}

Dehummer::Dehummer(float strength, float humFrequency, double sampleRate, int numChannelsToUse)
    : RestorationStage(numChannelsToUse, restoration::samplesFor(1.0, sampleRate),
                       restoration::samplesFor(1.0, sampleRate), restoration::samplesFor(1.0, sampleRate), false),
      rate(sampleRate),
      forcedFrequency(humFrequency > 0.0f ? juce::jlimit(20.0, 500.0, static_cast<double>(humFrequency)) : 0.0),
      maxDepth(1.0 - restoration::decibelsToGain(-(20.0 + 40.0 * clampStrength(strength)))),
      baseBandwidth(1.5 + 2.5 * clampStrength(strength)),
      gateDb(9.0 - 4.0 * clampStrength(strength)),
      numHarmonics(juce::jlimit(1, HumEstimate::maxHarmonics,
                                static_cast<int>(std::lround(3.0 + 13.0 * clampStrength(strength)))))
{
    const int length = getWorkSize();
    const int fftSize = juce::nextPowerOfTwo(length);
    fftOrder = Stft::getFftOrder(fftSize);
    fft = std::make_unique<juce::dsp::FFT>(fftOrder);
    fftBuffer.assign(toSize(2 * fftSize), 0.0f);
    analysisWindow = restoration::makePeriodicHann(length);
    const auto binHz = rate / fftSize;
    const int bins = std::min(fftSize / 2, static_cast<int>(std::ceil(analysisTopHz / binHz)) + 1);
    spectrum.assign(toSize(bins), 0.0);
    states.assign(toSize(getNumChannels()), {});
    updateNotches(forcedFrequency > 0.0 ? forcedFrequency : 50.0);
    trackedFrequency = 0.0;
}

Dehummer::~Dehummer() = default;

void Dehummer::updateNotches(double fundamental)
{
    trackedFrequency = fundamental;
    for (int k = 1; k <= HumEstimate::maxHarmonics; ++k)
    {
        auto& notch = notches[toSize(k - 1)];
        const auto frequency = k * fundamental;
        if (k > numHarmonics || frequency >= 0.45 * rate)
        {
            notch = {};
            continue;
        }
        const auto bandwidth = baseBandwidth + 0.25 * (k - 1);
        const auto w0 = 2.0 * juce::MathConstants<double>::pi * frequency / rate;
        const auto alpha = std::sin(w0) * bandwidth / (2.0 * frequency); // sin(w0) / (2Q), Q = f / bandwidth
        const auto a0 = 1.0 + alpha;
        notch.b0 = 1.0 / a0;
        notch.b1 = -2.0 * std::cos(w0) / a0;
        notch.b2 = 1.0 / a0;
        notch.a1 = notch.b1;
        notch.a2 = (1.0 - alpha) / a0;
    }
}

void Dehummer::processBlock(float* const* work, float* const* out)
{
    const int length = getWorkSize();
    const int history = getHistorySize();
    const int block = getBlockSize();
    const int channels = getNumChannels();
    const int fftSize = 1 << fftOrder;

    // Analyse the mix of the whole window: 1 s before the block, the block, 1 s ahead.
    auto* buffer = fftBuffer.data();
    const auto* w = analysisWindow.data();
    const auto channelScale = 1.0f / static_cast<float>(channels);
    for (int i = 0; i < length; ++i)
    {
        float mix = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            mix += work[ch][i];
        buffer[i] = mix * channelScale * w[i];
    }
    std::fill(buffer + length, buffer + 2 * fftSize, 0.0f);
    fft->performRealOnlyForwardTransform(buffer, true);

    const auto bins = static_cast<int>(spectrum.size());
    auto* s = spectrum.data();
    for (int k = 0; k < bins; ++k)
    {
        const auto re = static_cast<double>(buffer[2 * k]);
        const auto im = static_cast<double>(buffer[2 * k + 1]);
        s[k] = re * re + im * im;
    }

    const auto binHz = rate / fftSize;
    const auto maxFrequency = std::min(990.0, 0.45 * rate);
    const auto nominal = forcedFrequency > 0.0 ? forcedFrequency : lockedBase;
    const auto estimate = analyseSpectrum(s, bins, binHz, nominal, numHarmonics, maxFrequency);

    if (forcedFrequency <= 0.0 && lockedBase <= 0.0 && estimate.baseFrequency > 0.0 && estimate.score >= lockScore)
        lockedBase = estimate.baseFrequency;

    const bool found = estimate.baseFrequency > 0.0;
    if (found)
        updateNotches(estimate.fundamental);

    for (int k = 0; k < HumEstimate::maxHarmonics; ++k)
    {
        const auto index = toSize(k);
        const bool inRange = k < numHarmonics && (k + 1) * trackedFrequency <= maxFrequency;
        const bool prominent = forcedFrequency > 0.0 || estimate.prominenceDb[index] >= gateDb;
        targetDepth[index] = (found && inRange && prominent) ? maxDepth : 0.0;
    }

    for (int ch = 0; ch < channels; ++ch)
    {
        const auto* x = work[ch] + history;
        auto* y = out[ch];
        auto& channelStates = states[toSize(ch)];
        for (int i = 0; i < block; ++i)
        {
            auto v = static_cast<double>(x[i]);
            const auto t = static_cast<double>(i + 1) / static_cast<double>(block);
            for (int k = 0; k < numHarmonics; ++k)
            {
                const auto index = toSize(k);
                const auto& c = notches[index];
                auto& st = channelStates[index];
                const auto notched = c.b0 * v + c.b1 * st.x1 + c.b2 * st.x2 - c.a1 * st.y1 - c.a2 * st.y2;
                st.x2 = st.x1;
                st.x1 = v;
                st.y2 = st.y1;
                st.y1 = notched;
                const auto d = depth[index] + (targetDepth[index] - depth[index]) * t;
                v += d * (notched - v);
            }
            y[i] = static_cast<float>(v);
        }
    }

    depth = targetDepth;
}

} // namespace gedit::dsp
