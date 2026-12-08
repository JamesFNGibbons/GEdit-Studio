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

#include "DSP/Analysis/SpectrumAnalyser.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gedit::dsp::analysis
{

namespace
{
constexpr double pivotHz = 1000.0;
constexpr double lowestTiltHz = 10.0;
constexpr double maxElapsedSeconds = 1.0;
} // namespace

SpectrumAnalyser::SpectrumAnalyser()
    : fft(fftOrder),
      window(static_cast<size_t>(fftSize)),
      work(static_cast<size_t>(2 * fftSize)),
      measured(static_cast<size_t>(numBins), floorDb),
      smoothed(static_cast<size_t>(numBins), floorDb)
{
    // Periodic Hann: its coherent gain is exactly 0.5, which magnitudeToDb() undoes.
    for (size_t n = 0; n < window.size(); ++n)
        window[n] = static_cast<float>(
            0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(n) / static_cast<double>(fftSize)));
}

void SpectrumAnalyser::setSampleRate(double newSampleRate) noexcept
{
    if (newSampleRate > 0.0)
        sampleRate = newSampleRate;
}

void SpectrumAnalyser::reset() noexcept
{
    std::fill(measured.begin(), measured.end(), floorDb);
    std::fill(smoothed.begin(), smoothed.end(), floorDb);
}

float SpectrumAnalyser::magnitudeToDb(float magnitude) noexcept
{
    // A sine of amplitude A peaks at A * N/2 in an unwindowed FFT; the Hann window halves that.
    const auto amplitude = magnitude * 4.0f / static_cast<float>(fftSize);
    if (!(amplitude > 0.0f))
        return floorDb;
    return std::max(floorDb, 20.0f * std::log10(amplitude));
}

float SpectrumAnalyser::tiltDb(double frequencyHz, float dbPerOctave) noexcept
{
    const auto hz = std::max(frequencyHz, lowestTiltHz);
    return dbPerOctave * static_cast<float>(std::log2(hz / pivotHz));
}

float SpectrumAnalyser::smoothLevel(float previousDb, float targetDb, double elapsedSeconds,
                                    const Ballistics& b) noexcept
{
    const auto elapsed = std::clamp(elapsedSeconds, 0.0, maxElapsedSeconds);
    if (targetDb >= previousDb)
    {
        if (!(b.attackSeconds > 0.0f))
            return targetDb;
        const auto amount = 1.0 - std::exp(-elapsed / static_cast<double>(b.attackSeconds));
        return previousDb + (targetDb - previousDb) * static_cast<float>(amount);
    }
    const auto fallen = previousDb - b.decayDbPerSecond * static_cast<float>(elapsed);
    return std::max(fallen, targetDb);
}

void SpectrumAnalyser::process(const float* samples, double elapsedSeconds) noexcept
{
    if (samples == nullptr)
        return;
    for (size_t n = 0; n < static_cast<size_t>(fftSize); ++n)
        work[n] = samples[n] * window[n];
    std::fill(work.begin() + fftSize, work.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform(work.data(), true);

    for (int bin = 0; bin < numBins; ++bin)
    {
        const auto index = static_cast<size_t>(bin);
        auto db = magnitudeToDb(work[index]);
        if (db > floorDb && std::abs(tiltDbPerOctave) > 0.0f)
            db = std::max(floorDb, db + tiltDb(getBinFrequency(bin), tiltDbPerOctave));
        measured[index] = db;
    }
    advance(measured.data(), elapsedSeconds);
}

void SpectrumAnalyser::decay(double elapsedSeconds) noexcept
{
    std::fill(measured.begin(), measured.end(), floorDb);
    advance(measured.data(), elapsedSeconds);
}

void SpectrumAnalyser::advance(const float* targetDb, double elapsedSeconds) noexcept
{
    for (size_t i = 0; i < smoothed.size(); ++i)
        smoothed[i] = smoothLevel(smoothed[i], targetDb[i], elapsedSeconds, ballistics);
}

float SpectrumAnalyser::getBinDb(int bin) const noexcept
{
    return smoothed[static_cast<size_t>(std::clamp(bin, 0, numBins - 1))];
}

double SpectrumAnalyser::getBinFrequency(int bin) const noexcept
{
    return static_cast<double>(bin) * sampleRate / static_cast<double>(fftSize);
}

float SpectrumAnalyser::getLevelDb(double lowHz, double highHz) const noexcept
{
    const auto binsPerHz = static_cast<double>(fftSize) / sampleRate;
    const auto lowBin = std::clamp(std::min(lowHz, highHz) * binsPerHz, 0.0, static_cast<double>(numBins - 1));
    const auto highBin = std::clamp(std::max(lowHz, highHz) * binsPerHz, 0.0, static_cast<double>(numBins - 1));

    const auto first = static_cast<int>(std::ceil(lowBin));
    const auto last = static_cast<int>(std::floor(highBin));
    if (last - first >= 1)
    {
        auto loudest = floorDb;
        for (int bin = first; bin <= last; ++bin)
            loudest = std::max(loudest, smoothed[static_cast<size_t>(bin)]);
        return loudest;
    }

    // Narrower than a bin: interpolate between the two bins around the centre.
    const auto centre = 0.5 * (lowBin + highBin);
    const auto below = std::clamp(static_cast<int>(std::floor(centre)), 0, numBins - 1);
    const auto above = std::min(below + 1, numBins - 1);
    const auto fraction = static_cast<float>(centre - static_cast<double>(below));
    const auto a = smoothed[static_cast<size_t>(below)];
    const auto b = smoothed[static_cast<size_t>(above)];
    return a + (b - a) * fraction;
}

} // namespace gedit::dsp::analysis
