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

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

/** Small numeric helpers shared by the restoration modules (Source/DSP/Restoration). All are pure
    functions: any thread. */
namespace gedit::dsp::restoration
{

/** A non-negative int as a size_t, for container sizes. */
constexpr size_t toSize(int n) noexcept { return static_cast<size_t>(n); }

/** The number of samples in `seconds` at `sampleRate`, at least `minimum`. */
inline int samplesFor(double seconds, double sampleRate, int minimum = 1) noexcept
{
    return std::max(minimum, static_cast<int>(std::lround(seconds * sampleRate)));
}

/** A length tuned at 44.1 kHz, scaled to `sampleRate`, at least `minimum`. */
inline int scaledFor(int samplesAt44k, double sampleRate, int minimum = 1) noexcept
{
    return std::max(minimum, static_cast<int>(std::lround(static_cast<double>(samplesAt44k) * sampleRate / 44100.0)));
}

/** dB to a linear amplitude gain. */
inline double decibelsToGain(double decibels) noexcept { return std::pow(10.0, decibels / 20.0); }

/** A power ratio in dB, never below `floorDb` (0 and negative powers give the floor). */
inline double powerToDecibels(double power, double floorDb = -200.0) noexcept
{
    return power > 0.0 ? std::max(floorDb, 10.0 * std::log10(power)) : floorDb;
}

/** The exponential integral E1(x) for x > 0, from Abramowitz and Stegun 5.1.53 (x < 1) and 5.1.56
    (x >= 1); relative error below 1e-4, which is plenty for a spectral gain. Used by the
    Ephraim-Malah log-spectral amplitude estimator. Non-positive x is clamped to a tiny value. */
inline double exponentialIntegral(double x) noexcept
{
    x = std::max(x, 1.0e-12);
    if (x < 1.0)
        return -std::log(x) - 0.57721566 +
               x * (0.99999193 + x * (-0.24991055 + x * (0.05519968 + x * (-0.00976004 + x * 0.00107857))));

    const auto numerator = x * x + 2.334733 * x + 0.250621;
    const auto denominator = x * x + 3.330657 * x + 1.681534;
    return std::exp(-x) / x * numerator / denominator;
}

/** The median of `values` (reorders them); 0 when empty. */
inline double medianOf(std::vector<double>& values)
{
    if (values.empty())
        return 0.0;
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

/** A periodic Hann window of `size` samples (w[0] = 0). */
inline std::vector<float> makePeriodicHann(int size)
{
    std::vector<float> window(toSize(std::max(0, size)));
    auto* w = window.data();
    for (int n = 0; n < size; ++n)
        w[n] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * n / size));
    return window;
}

/** Amplitude of a sinusoid at `frequency` in x[0, numSamples), measured with a Hann-weighted DTFT
    (the result is the peak amplitude of a steady tone). Double precision throughout. */
inline double measureToneAmplitude(const float* x, int numSamples, double frequency, double sampleRate) noexcept
{
    if (numSamples < 2)
        return 0.0;
    const auto omega = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    double re = 0.0, im = 0.0, weightSum = 0.0;
    for (int n = 0; n < numSamples; ++n)
    {
        const auto w = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * (n + 0.5) / numSamples);
        const auto v = w * static_cast<double>(x[n]);
        re += v * std::cos(omega * n);
        im -= v * std::sin(omega * n);
        weightSum += w;
    }
    return 2.0 * std::sqrt(re * re + im * im) / weightSum;
}

} // namespace gedit::dsp::restoration
