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

#include "DSP/Restoration/Dehisser.h"

#include "DSP/Restoration/RestorationMath.h"
#include "DSP/Spectral/Stft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace gedit::dsp
{

using restoration::toSize;

namespace
{

double clampStrength(float strength) { return static_cast<double>(juce::jlimit(0.0f, 1.0f, strength)); }

/** Smoothing of the periodogram that minimum statistics tracks (per hop). */
constexpr double periodogramSmoothing = 0.85;
/** Martin's bias compensation: the minimum of a smoothed periodogram sits about 3 dB under its mean. */
constexpr double minimumBias = 2.0;
/** Decision-directed weight of the previous frame's clean estimate. */
constexpr double decisionDirectedAlpha = 0.98;
/** The 1.5 that a periodic Hann analysis and synthesis pair sums to at a quarter-frame hop. */
constexpr double windowSquaredSum = 1.5;

} // namespace

int Dehisser::getFrameSizeFor(double sampleRate) noexcept
{
    int size = 2048;
    for (auto rate = sampleRate; rate > 64000.0 && size < 16384; rate *= 0.5)
        size *= 2;
    return size;
}

Dehisser::Dehisser(float strength, bool preserveTransients, double sampleRate, int numChannelsToUse)
    : RestorationStage(numChannelsToUse, getFrameSizeFor(sampleRate) / 4,
                       getFrameSizeFor(sampleRate) - getFrameSizeFor(sampleRate) / 4, 0, false,
                       getFrameSizeFor(sampleRate) - getFrameSizeFor(sampleRate) / 4),
      frameSize(getFrameSizeFor(sampleRate)),
      hopSize(frameSize / 4),
      numBins(frameSize / 2 + 1),
      fft(Stft::getFftOrder(frameSize)),
      window(restoration::makePeriodicHann(frameSize)),
      keepTransients(preserveTransients),
      overSubtraction(1.0 + 1.5 * clampStrength(strength)),
      aprioriFloor(std::pow(10.0, (-15.0 - 15.0 * clampStrength(strength)) / 10.0)),
      gainFloor(restoration::decibelsToGain(-4.0 - 16.0 * clampStrength(strength))),
      subwindowFrames(std::max(2, static_cast<int>(std::lround(1.5 * sampleRate / (8.0 * hopSize))))),
      warmupFrames(frameSize / hopSize)
{
    const auto bins = toSize(numBins);
    spectra.assign(toSize(getNumChannels()), std::vector<float>(toSize(2 * frameSize), 0.0f));
    accumulators.assign(toSize(getNumChannels()), std::vector<float>(toSize(frameSize), 0.0f));
    for (auto* v :
         {&power, &smoothed, &subMinimum, &rawNoise, &noise, &previousClean, &rawGain, &gain, &smoothedGain, &apriori})
        v->assign(bins, 0.0);
    ring.assign(bins * toSize(numSubwindows), 0.0);
}

Dehisser::~Dehisser() = default;

void Dehisser::setNoiseProfile(const juce::AudioBuffer<float>& noiseOnly)
{
    const int length = noiseOnly.getNumSamples();
    const int channels = noiseOnly.getNumChannels();
    if (length < frameSize || channels <= 0)
        return;

    profile.assign(toSize(numBins), 0.0);
    std::vector<float> buffer(toSize(2 * frameSize));
    auto* b = buffer.data();
    const auto* w = window.data();
    auto* prof = profile.data();
    int frames = 0;

    for (int start = 0; start + frameSize <= length; start += hopSize)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto* x = noiseOnly.getReadPointer(ch, start);
            for (int n = 0; n < frameSize; ++n)
                b[n] = x[n] * w[n];
            std::fill(b + frameSize, b + 2 * frameSize, 0.0f);
            fft.performRealOnlyForwardTransform(b, true);
            for (int k = 0; k < numBins; ++k)
            {
                const auto re = static_cast<double>(b[2 * k]);
                const auto im = static_cast<double>(b[2 * k + 1]);
                prof[k] += re * re + im * im;
            }
            ++frames;
        }
    }

    for (int k = 0; k < numBins; ++k)
        prof[k] /= static_cast<double>(frames);
    hasProfile = true;
}

void Dehisser::updateNoiseEstimate()
{
    auto* noiseData = noise.data();
    if (hasProfile)
    {
        std::copy(profile.begin(), profile.end(), noise.begin());
        return;
    }

    // The first frames still overlap the silence before the stream: no estimate yet (unity gain).
    if (framesSeen < warmupFrames)
    {
        std::fill(noise.begin(), noise.end(), 0.0);
        return;
    }

    const auto* p = power.data();
    auto* smooth = smoothed.data();
    auto* subMin = subMinimum.data();
    if (framesSeen == warmupFrames)
    {
        std::copy(power.begin(), power.end(), smoothed.begin());
        std::copy(power.begin(), power.end(), subMinimum.begin());
    }
    else
    {
        for (int k = 0; k < numBins; ++k)
        {
            smooth[k] = periodogramSmoothing * smooth[k] + (1.0 - periodogramSmoothing) * p[k];
            subMin[k] = std::min(subMin[k], smooth[k]);
        }
    }

    // Refresh every frame until the first sub-window is complete, then once per sub-window.
    auto refresh = framesSeen - warmupFrames < subwindowFrames;
    if (++framesInSubwindow >= subwindowFrames)
    {
        std::copy(subMinimum.begin(), subMinimum.end(),
                  ring.begin() + static_cast<std::ptrdiff_t>(toSize(ringPosition) * toSize(numBins)));
        ringPosition = (ringPosition + 1) % numSubwindows;
        ringFilled = std::min(numSubwindows, ringFilled + 1);
        framesInSubwindow = 0;
        std::copy(smoothed.begin(), smoothed.end(), subMinimum.begin());
        refresh = true;
    }
    if (!refresh)
        return;

    auto* raw = rawNoise.data();
    const auto* ringData = ring.data();
    for (int k = 0; k < numBins; ++k)
    {
        auto minimum = subMin[k];
        for (int u = 0; u < ringFilled; ++u)
            minimum = std::min(minimum, ringData[u * numBins + k]);
        raw[k] = minimumBias * minimum;
    }

    // Noise is spectrally smooth; a steady tone is a narrow peak. Limiting each bin to the median of
    // its neighbourhood keeps sustained notes (and hum) out of the noise profile.
    for (int k = 0; k < numBins; ++k)
    {
        const int halfWidth = std::max(6, k / 12);
        const int low = std::max(0, k - halfWidth);
        const int high = std::min(numBins - 1, k + halfWidth);
        scratch.assign(raw + low, raw + high + 1);
        noiseData[k] = std::min(raw[k], restoration::medianOf(scratch));
    }
}

void Dehisser::processBlock(float* const* work, float* const* out)
{
    const int channels = getNumChannels();
    const auto* w = window.data();
    auto* p = power.data();
    std::fill(power.begin(), power.end(), 0.0);

    for (int ch = 0; ch < channels; ++ch)
    {
        auto* s = spectra[toSize(ch)].data();
        const auto* x = work[ch];
        for (int n = 0; n < frameSize; ++n)
            s[n] = x[n] * w[n];
        std::fill(s + frameSize, s + 2 * frameSize, 0.0f);
        fft.performRealOnlyForwardTransform(s, true);
        for (int k = 0; k < numBins; ++k)
        {
            const auto re = static_cast<double>(s[2 * k]);
            const auto im = static_cast<double>(s[2 * k + 1]);
            p[k] += re * re + im * im;
        }
    }

    double total = 0.0;
    for (int k = 0; k < numBins; ++k)
    {
        p[k] /= static_cast<double>(channels);
        total += p[k];
    }

    updateNoiseEstimate();

    // A sudden broadband rise is an attack: let the gain follow it at once rather than through
    // the decision-directed smoothing's one-frame lag.
    auto alpha = decisionDirectedAlpha;
    if (keepTransients && framesSeen > warmupFrames && total > 4.0 * recentEnergy + 1.0e-12)
        alpha = 0.0;
    recentEnergy = framesSeen == 0 ? total : 0.7 * recentEnergy + 0.3 * total;

    const auto* noiseData = noise.data();
    auto* clean = previousClean.data();
    auto* raw = rawGain.data();
    auto* xiData = apriori.data();
    for (int k = 0; k < numBins; ++k)
    {
        const auto lambda = overSubtraction * noiseData[k] + 1.0e-20;
        const auto gamma = p[k] / lambda;
        const auto maximumLikelihood = std::max(gamma - 1.0, 0.0);
        auto xi = framesSeen == 0 ? maximumLikelihood : alpha * clean[k] / lambda + (1.0 - alpha) * maximumLikelihood;
        xi = std::max(xi, aprioriFloor);
        const auto v = std::max(xi * gamma / (1.0 + xi), 1.0e-10);
        const auto g = xi / (1.0 + xi) * std::exp(0.5 * restoration::exponentialIntegral(v));
        raw[k] = std::isfinite(g) ? std::min(g, 1.0) : 1.0;
        xiData[k] = xi;
    }

    // Musical noise: a 5-bin median across frequency removes isolated gain spikes but keeps the
    // plateau a real partial makes.
    auto* g = gain.data();
    for (int k = 0; k < numBins; ++k)
    {
        std::array<double, 5> values{};
        for (int d = -2; d <= 2; ++d)
            values[toSize(d + 2)] = raw[std::clamp(k + d, 0, numBins - 1)];
        std::nth_element(values.begin(), values.begin() + 2, values.end());
        g[k] = values[2];
    }

    auto* smoothG = smoothedGain.data();
    for (int k = 0; k < numBins; ++k)
    {
        auto value = g[k];
        if (xiData[k] < 1.0 && framesSeen > 0)
            value = 0.5 * smoothG[k] + 0.5 * value; // low SNR: smooth over time too
        smoothG[k] = value;
        value = std::max(value, gainFloor);
        g[k] = value;
        clean[k] = value * value * p[k];
    }

    const auto scale = 1.0 / windowSquaredSum;
    for (int ch = 0; ch < channels; ++ch)
    {
        auto* s = spectra[toSize(ch)].data();
        for (int k = 0; k < numBins; ++k)
        {
            const auto factor = static_cast<float>(g[k]);
            s[2 * k] *= factor;
            s[2 * k + 1] *= factor;
        }
        fft.performRealOnlyInverseTransform(s);

        auto* acc = accumulators[toSize(ch)].data();
        for (int n = 0; n < frameSize; ++n)
            acc[n] += static_cast<float>(static_cast<double>(s[n]) * static_cast<double>(w[n]) * scale);

        std::copy(acc, acc + hopSize, out[ch]);
        std::memmove(acc, acc + hopSize, toSize(frameSize - hopSize) * sizeof(float));
        std::fill(acc + frameSize - hopSize, acc + frameSize, 0.0f);
    }

    ++framesSeen;
}

} // namespace gedit::dsp
