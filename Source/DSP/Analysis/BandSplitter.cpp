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

#include "DSP/Analysis/BandSplitter.h"

#include <cmath>
#include <complex>

namespace gedit::dsp::analysis
{

BandSplitter::Biquad BandSplitter::Biquad::butterworth(double sampleRate, double frequency, bool isHighPass) noexcept
{
    // RBJ cookbook low/high-pass with Q = 1/sqrt(2) (Butterworth), so alpha = sin(w0) / (2Q).
    const auto w0 = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const auto cosW0 = std::cos(w0);
    const auto alpha = std::sin(w0) / juce::MathConstants<double>::sqrt2;
    const auto a0 = 1.0 + alpha;

    Biquad q;
    q.b0 = (isHighPass ? 1.0 + cosW0 : 1.0 - cosW0) * 0.5 / a0;
    q.b1 = (isHighPass ? -2.0 : 2.0) * q.b0;
    q.b2 = q.b0;
    q.a1 = -2.0 * cosW0 / a0;
    q.a2 = (1.0 - alpha) / a0;
    return q;
}

double BandSplitter::Biquad::groupDelay(double omega) const noexcept
{
    // -d(phase)/d(omega), from the phase turned across a small step either side.
    const auto response = [this](double w)
    {
        const auto z1 = std::polar(1.0, -w);
        const auto z2 = std::polar(1.0, -2.0 * w);
        return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
    };
    constexpr double step = 1.0e-5;
    return -std::arg(response(omega + step) / response(omega - step)) / (2.0 * step);
}

void BandSplitter::prepare(double sampleRate, double lowCrossoverHz, double highCrossoverHz) noexcept
{
    sampleRate = juce::jmax(1000.0, sampleRate);
    const auto maxHz = sampleRate * 0.45;
    lowCrossoverHz = juce::jlimit(10.0, maxHz * 0.5, lowCrossoverHz);
    highCrossoverHz = juce::jlimit(lowCrossoverHz * 1.5, maxHz, highCrossoverHz);
    rate = sampleRate;
    lowCrossover = lowCrossoverHz;
    highCrossover = highCrossoverHz;

    lowPass.set(sampleRate, lowCrossoverHz, false);
    midHighPass.set(sampleRate, lowCrossoverHz, true);
    midLowPass.set(sampleRate, highCrossoverHz, false);
    highPass.set(sampleRate, highCrossoverHz, true);
}

void BandSplitter::reset() noexcept
{
    lowPass.reset();
    midHighPass.reset();
    midLowPass.reset();
    highPass.reset();
}

BandSplitter::Bands BandSplitter::process(float input) noexcept
{
    const auto x = static_cast<double>(input);
    Bands bands;
    bands.low = static_cast<float>(lowPass.process(x));
    bands.mid = static_cast<float>(midLowPass.process(midHighPass.process(x)));
    bands.high = static_cast<float>(highPass.process(x));
    return bands;
}

BandSplitter::Delays BandSplitter::getGroupDelays() const noexcept
{
    // Band middles: from the bottom of hearing up to the low crossover (kick and bass), between
    // the two crossovers, and from the high crossover up to 16 kHz (or near Nyquist).
    constexpr double bottomHz = 20.0;
    const auto topHz = juce::jmax(highCrossover, juce::jmin(16000.0, rate * 0.45));
    const auto omega = [this](double hz) { return juce::MathConstants<double>::twoPi * hz / rate; };
    const auto mid = omega(std::sqrt(lowCrossover * highCrossover));

    Delays delays;
    delays.low = lowPass.groupDelay(omega(std::sqrt(bottomHz * lowCrossover)));
    delays.mid = midHighPass.groupDelay(mid) + midLowPass.groupDelay(mid);
    delays.high = highPass.groupDelay(omega(std::sqrt(highCrossover * topHz)));
    return delays;
}

} // namespace gedit::dsp::analysis
