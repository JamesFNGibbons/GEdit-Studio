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

#include "DSP/Analysis/BandWaveform.h"

#include <cmath>

namespace gedit::dsp::analysis
{

float BandWaveform::getPeak() const noexcept
{
    float peak = 0.0f;
    for (const auto& bin : bins)
        peak = juce::jmax(peak, bin.peak);
    return peak;
}

BandWaveform::Bin BandWaveform::summarise(double startSeconds, double endSeconds) const noexcept
{
    if (bins.empty() || binSeconds <= 0.0)
        return {};

    const auto count = static_cast<juce::int64>(bins.size());
    const auto first = static_cast<juce::int64>(std::floor(startSeconds / binSeconds));
    // Bins that start before endSeconds; always at least the first one.
    const auto last = juce::jmax(first + 1, static_cast<juce::int64>(std::ceil(endSeconds / binSeconds)));
    const auto from = juce::jmax<juce::int64>(0, first);
    const auto to = juce::jmin(count, last);
    if (from >= to)
        return {};

    Bin merged;
    double low = 0.0, mid = 0.0, high = 0.0;
    for (auto i = from; i < to; ++i)
    {
        const auto& bin = bins[static_cast<size_t>(i)];
        merged.peak = juce::jmax(merged.peak, bin.peak);
        low += bin.low;
        mid += bin.mid;
        high += bin.high;
    }
    const auto n = static_cast<double>(to - from);
    merged.low = static_cast<float>(low / n);
    merged.mid = static_cast<float>(mid / n);
    merged.high = static_cast<float>(high / n);
    return merged;
}

std::array<float, 3> BandWaveform::colourMix(const Bin& bin, const ColourMapping& mapping) noexcept
{
    std::array<float, 3> mix{std::sqrt(juce::jmax(0.0f, bin.low)) * juce::jmax(0.0f, mapping.lowWeight),
                             std::sqrt(juce::jmax(0.0f, bin.mid)) * juce::jmax(0.0f, mapping.midWeight),
                             std::sqrt(juce::jmax(0.0f, bin.high)) * juce::jmax(0.0f, mapping.highWeight)};

    const auto largest = juce::jmax(mix[0], mix[1], mix[2]);
    if (largest <= 1.0e-9f)
        return {0.0f, 0.0f, 0.0f};

    for (auto& m : mix)
        m = std::pow(m / largest, juce::jmax(0.01f, mapping.contrast));
    return mix;
}

// =============================================================================================
void BandWaveformAnalyser::prepare(double sampleRate, double binSeconds, juce::int64 expectedSamples)
{
    sampleRate = juce::jmax(1.0, sampleRate);
    samplesPerBin = juce::jmax(1, juce::roundToInt(binSeconds * sampleRate));
    splitter.prepare(sampleRate);
    splitter.reset();

    // Delay the peak and each band so they all match the latest band.
    const auto delays = splitter.getGroupDelays();
    const auto low = juce::jmax(0, juce::roundToInt(delays.low));
    const auto mid = juce::jmax(0, juce::roundToInt(delays.mid));
    const auto high = juce::jmax(0, juce::roundToInt(delays.high));
    alignment = juce::jmax(low, mid, high);
    toSkip = alignment;
    peakDelay.setLength(alignment);
    lowDelay.setLength(alignment - low);
    midDelay.setLength(alignment - mid);
    highDelay.setLength(alignment - high);

    result = {};
    result.binSeconds = samplesPerBin / sampleRate;
    if (expectedSamples > 0)
        result.bins.reserve(static_cast<size_t>(expectedSamples / samplesPerBin + 1));

    samplesInBin = 0;
    binPeak = 0.0f;
    sumLow = sumMid = sumHigh = 0.0;
}

void BandWaveformAnalyser::process(const float* left, const float* right, int numSamples)
{
    if (left == nullptr)
        return;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto l = left[i];
        const auto r = right != nullptr ? right[i] : l;
        processSample(juce::jmax(std::abs(l), std::abs(r)), 0.5f * (l + r));
    }
}

void BandWaveformAnalyser::processSample(float peak, float mono)
{
    const auto bands = splitter.process(mono);
    const auto alignedPeak = peakDelay.process(peak);
    const auto low = lowDelay.process(bands.low * bands.low);
    const auto mid = midDelay.process(bands.mid * bands.mid);
    const auto high = highDelay.process(bands.high * bands.high);

    // The first aligned samples are from before the input began.
    if (toSkip > 0)
    {
        --toSkip;
        return;
    }

    binPeak = juce::jmax(binPeak, alignedPeak);
    sumLow += static_cast<double>(low);
    sumMid += static_cast<double>(mid);
    sumHigh += static_cast<double>(high);

    if (++samplesInBin == samplesPerBin)
        flushBin();
}

void BandWaveformAnalyser::flushBin()
{
    const auto n = static_cast<double>(juce::jmax(1, samplesInBin));
    result.bins.push_back(
        {binPeak, static_cast<float>(sumLow / n), static_cast<float>(sumMid / n), static_cast<float>(sumHigh / n)});
    samplesInBin = 0;
    binPeak = 0.0f;
    sumLow = sumMid = sumHigh = 0.0;
}

BandWaveform BandWaveformAnalyser::finish()
{
    // Run on through silence for as long as the analysis lags, so the bins cover exactly the input
    // and the last ones get the energy still inside the filters.
    if (toSkip < alignment)
        for (int i = 0; i < alignment; ++i)
            processSample(0.0f, 0.0f);

    if (samplesInBin > 0)
        flushBin();
    auto out = std::move(result);
    result = {};
    return out;
}

} // namespace gedit::dsp::analysis
