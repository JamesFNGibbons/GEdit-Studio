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

#include "DSP/Resampling/SincResampler.h"

#include <cmath>
#include <limits>
#include <numeric>

namespace gedit::dsp
{

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;

// Longest buffer we'll produce: leaves headroom for the int arithmetic JUCE does on lengths.
constexpr double maxLength = static_cast<double>(std::numeric_limits<int>::max() / 4);

// Output samples between cancel checks.
constexpr int cancelInterval = 4096;

// Rates above this are not treated as whole numbers (and nothing real is that high anyway).
constexpr double maxExactRate = 1.0e7;

/** The zeroth-order modified Bessel function of the first kind, by its power series. */
double besselI0(double x)
{
    double sum = 1.0, term = 1.0;
    const auto halfX = x / 2.0;
    for (int k = 1; k < 200; ++k)
    {
        term *= (halfX / k) * (halfX / k);
        sum += term;
        if (term < sum * 1.0e-17)
            break;
    }
    return sum;
}

/** Kaiser's beta for a stopband attenuation of `db` decibels. */
double kaiserBeta(double db)
{
    if (db > 50.0)
        return 0.1102 * (db - 8.7);
    if (db >= 21.0)
        return 0.5842 * std::pow(db - 21.0, 0.4) + 0.07886 * (db - 21.0);
    return 0.0;
}

bool isWhole(double rate) { return rate > 0.0 && rate <= maxExactRate && std::floor(rate) == rate; }
} // namespace

SincResampler::SincResampler(double inputRate, double outputRate) : SincResampler(inputRate, outputRate, Settings{}) {}

SincResampler::SincResampler(double inputRate, double outputRate, Settings settings)
    : inRate(inputRate),
      outRate(outputRate)
{
    valid = inRate > 0.0 && outRate > 0.0 && std::isfinite(inRate) && std::isfinite(outRate);
    if (!valid)
        return;

    // Band edges from the lower rate's Nyquist; the cutoff sits in the middle of the transition.
    const auto nyquist = std::min(inRate, outRate) / 2.0;
    const auto passHz = juce::jlimit(0.1, 0.999, settings.passbandEdge) * nyquist;
    const auto stopHz = nyquist;
    const auto cutoff = (passHz + stopHz) / 2.0 / inRate; // cycles per input sample
    const auto transition = 2.0 * pi * (stopHz - passHz) / inRate;
    const auto attenuation = juce::jmax(21.0, settings.stopbandDb);
    const auto beta = kaiserBeta(attenuation);
    const auto taps = (attenuation - 7.95) / (2.285 * transition) + 1.0;
    halfLength = juce::jmax(1, static_cast<int>(std::ceil(taps / 2.0)));

    if (isWhole(inRate) && isWhole(outRate))
    {
        const auto in = static_cast<std::int64_t>(inRate);
        const auto out = static_cast<std::int64_t>(outRate);
        const auto divisor = std::gcd(in, out);
        upFactor = out / divisor;
        downFactor = in / divisor;
        exact = upFactor <= maxExactPhases;
    }

    numPhases = exact ? static_cast<int>(upFactor) : interpolatedPhases;
    const auto rows = exact ? numPhases : numPhases + 1; // the extra row is phase 1.0, for interpolation
    const auto width = static_cast<size_t>(2 * halfLength);
    table.resize(static_cast<size_t>(rows) * width);

    for (int phase = 0; phase < rows; ++phase)
    {
        auto* row = table.data() + static_cast<size_t>(phase) * width;
        const auto frac = static_cast<double>(phase) / numPhases;
        double sum = 0.0;
        for (size_t j = 0; j < width; ++j)
        {
            // Tap j reads input sample base - halfLength + 1 + j, at this distance from the output time.
            const auto distance = frac + halfLength - 1 - static_cast<double>(j);
            row[j] = kernel(distance, cutoff, beta);
            sum += row[j];
        }
        for (size_t j = 0; j < width; ++j)
            row[j] /= sum;
    }
}

double SincResampler::kernel(double t, double cutoff, double beta) const
{
    const auto x = t / halfLength;
    if (std::abs(x) > 1.0)
        return 0.0;

    const auto window = besselI0(beta * std::sqrt(1.0 - x * x)) / besselI0(beta);
    const auto arg = 2.0 * cutoff * t;
    const auto sinc = std::abs(arg) < 1.0e-12 ? 1.0 : std::sin(pi * arg) / (pi * arg);
    return 2.0 * cutoff * sinc * window;
}

std::optional<int> SincResampler::getOutputLength(int inputLength) const noexcept
{
    if (!valid || inputLength < 0)
        return std::nullopt;

    const auto length = std::ceil(static_cast<double>(inputLength) * outRate / inRate);
    if (!(length <= maxLength))
        return std::nullopt;
    return static_cast<int>(length);
}

bool SincResampler::process(const juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& output,
                            const std::atomic<bool>* cancel) const
{
    const auto inLen = input.getNumSamples();
    const auto outLen = getOutputLength(inLen);
    if (!outLen.has_value())
        return false;

    output.setSize(input.getNumChannels(), *outLen, false, false, true);

    const auto width = 2 * halfLength;
    const auto step = inRate / outRate;
    std::vector<double> coefficients(static_cast<size_t>(width));

    for (int n = 0; n < *outLen; ++n)
    {
        if (n % cancelInterval == 0 && cancel != nullptr && cancel->load(std::memory_order_relaxed))
            return false;

        // The output time in input samples, split into a whole base and a phase.
        std::int64_t base = 0;
        const double* row = nullptr;
        if (exact)
        {
            const auto numerator = static_cast<std::int64_t>(n) * downFactor;
            base = numerator / upFactor;
            row = table.data() + static_cast<size_t>(numerator % upFactor) * static_cast<size_t>(width);
        }
        else
        {
            const auto position = static_cast<double>(n) * step;
            const auto whole = std::floor(position);
            base = static_cast<std::int64_t>(whole);
            const auto phase = (position - whole) * numPhases;
            const auto lower = juce::jlimit(0, numPhases - 1, static_cast<int>(phase));
            const auto mix = phase - lower;
            const auto* a = table.data() + static_cast<size_t>(lower) * static_cast<size_t>(width);
            const auto* b = a + width;
            for (int j = 0; j < width; ++j)
                coefficients[static_cast<size_t>(j)] = a[j] + (b[j] - a[j]) * mix;
            row = coefficients.data();
        }

        const auto first = base - halfLength + 1; // input index of tap 0
        const auto from = static_cast<int>(std::max<std::int64_t>(0, -first));
        const auto to = static_cast<int>(std::min<std::int64_t>(width, inLen - first));

        for (int ch = 0; ch < input.getNumChannels(); ++ch)
        {
            const auto* in = input.getReadPointer(ch);
            double sum = 0.0;
            for (int j = from; j < to; ++j)
                sum += row[j] * static_cast<double>(in[first + j]);
            output.setSample(ch, n, static_cast<float>(sum));
        }
    }

    return true;
}

bool SincResampler::resample(const juce::AudioBuffer<float>& input, double inputRate, double outputRate,
                             juce::AudioBuffer<float>& output, const std::atomic<bool>* cancel)
{
    return SincResampler(inputRate, outputRate).process(input, output, cancel);
}

} // namespace gedit::dsp
