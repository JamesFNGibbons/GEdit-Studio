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

#include "DSP/Mastering/LoudnessMeter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gedit::dsp
{

namespace
{
constexpr double absoluteGate = -70.0;
constexpr double integratedRelativeGate = -10.0;
constexpr double rangeRelativeGate = -20.0;
constexpr double histogramTop = 10.0;
constexpr int binsPerDb = 100;
constexpr int numBins = static_cast<int>((histogramTop - absoluteGate) * binsPerDb);

/** BS.1770 loudness of a weighted mean-square energy, floored at the meter's minus infinity. */
double energyToLufs(double energy) noexcept
{
    if (energy <= 0.0)
        return static_cast<double>(LoudnessMeter::minusInfinity);
    return std::max(static_cast<double>(LoudnessMeter::minusInfinity), -0.691 + 10.0 * std::log10(energy));
}

int binOf(double lufs) noexcept
{
    return std::clamp(static_cast<int>(std::floor((lufs - absoluteGate) * binsPerDb)), 0, numBins - 1);
}

/** The first bin whose blocks are all above `gateLufs`. */
int firstBinAbove(double gateLufs) noexcept
{
    return std::clamp(static_cast<int>(std::ceil((gateLufs - absoluteGate) * binsPerDb)), 0, numBins);
}

double binCentre(int bin) noexcept
{
    return absoluteGate + (static_cast<double>(bin) + 0.5) / static_cast<double>(binsPerDb);
}

float toDecibels(float amplitude) noexcept
{
    return amplitude > 0.0f ? std::max(LoudnessMeter::minusInfinity, 20.0f * std::log10(amplitude))
                            : LoudnessMeter::minusInfinity;
}
} // namespace

//======================================================================================================================
void LoudnessMeter::Histogram::allocate()
{
    energy.assign(static_cast<size_t>(numBins), 0.0);
    count.assign(static_cast<size_t>(numBins), 0);
}

void LoudnessMeter::Histogram::clear() noexcept
{
    std::fill(energy.begin(), energy.end(), 0.0);
    std::fill(count.begin(), count.end(), 0);
    total = 0;
    totalEnergy = 0.0;
}

void LoudnessMeter::Histogram::add(double blockEnergy, double lufs) noexcept
{
    if (lufs <= absoluteGate || energy.empty())
        return;
    const auto bin = static_cast<size_t>(binOf(lufs));
    energy[bin] += blockEnergy;
    ++count[bin];
    ++total;
    totalEnergy += blockEnergy;
}

//======================================================================================================================
LoudnessMeter::LoudnessMeter()
{
    blocks.allocate();
    shortTerms.allocate();
}

void LoudnessMeter::prepare(double sampleRate, int maxBlockSize, int numChannels)
{
    juce::ignoreUnused(maxBlockSize);
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;

    // K-weighting for any sample rate, from the analogue prototypes behind the BS.1770 48 kHz coefficients
    // (the same derivation libebur128 uses).
    {
        const auto f0 = 1681.974450955533;
        const auto gainDb = 3.999843853973347;
        const auto q = 0.7071752369554196;
        const auto k = std::tan(std::numbers::pi * f0 / currentSampleRate);
        const auto vh = std::pow(10.0, gainDb / 20.0);
        const auto vb = std::pow(vh, 0.4996667741545416);
        const auto a0 = 1.0 + k / q + k * k;
        preFilterCoefficients = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0,
                                 (vh - vb * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    }
    {
        const auto f0 = 38.13547087602444;
        const auto q = 0.5003270373238773;
        const auto k = std::tan(std::numbers::pi * f0 / currentSampleRate);
        const auto a0 = 1.0 + k / q + k * k;
        highPassCoefficients = {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    }

    channels.assign(static_cast<size_t>(std::max(0, numChannels)), {});
    const auto surround = numChannels >= 6;
    for (size_t channel = 0; channel < channels.size(); ++channel)
    {
        auto& state = channels[channel];
        state.weight = 1.0;
        if (surround && channel == 3)
            state.weight = 0.0; // LFE
        else if (surround && (channel == 4 || channel == 5))
            state.weight = 1.41;
    }

    hopLength = std::max(1, static_cast<int>(std::lround(currentSampleRate * 0.1)));
    reset();
}

void LoudnessMeter::reset()
{
    for (auto& channel : channels)
    {
        channel.preFilter.reset();
        channel.highPass.reset();
        channel.truePeak.reset();
        channel.samplePeak = channel.interSamplePeak = 0.0f;
    }
    hopPosition = 0;
    hopEnergy = 0.0;
    hops.fill(0.0);
    hopsWritten = 0;
    blocks.clear();
    shortTerms.clear();

    momentary.store(minusInfinity, std::memory_order_relaxed);
    shortTerm.store(minusInfinity, std::memory_order_relaxed);
    integrated.store(minusInfinity, std::memory_order_relaxed);
    range.store(0.0f, std::memory_order_relaxed);
    truePeak.store(minusInfinity, std::memory_order_relaxed);
    samplePeak.store(minusInfinity, std::memory_order_relaxed);
}

//======================================================================================================================
void LoudnessMeter::process(const juce::AudioBuffer<float>& block, int numSamples) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    const auto numChannels = std::min(static_cast<size_t>(std::max(0, block.getNumChannels())), channels.size());
    const auto length = std::clamp(numSamples, 0, block.getNumSamples());
    if (numChannels == 0 || length == 0)
        return;

    int done = 0;
    while (done < length)
    {
        const auto run = std::min(hopLength - hopPosition, length - done);
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto& state = channels[channel];
            const auto* data = block.getReadPointer(static_cast<int>(channel), done);
            double sum = 0.0;
            for (int i = 0; i < run; ++i)
            {
                const auto x = data[i];
                state.samplePeak = std::max(state.samplePeak, std::abs(x));
                state.interSamplePeak = std::max(state.interSamplePeak, state.truePeak.process(x));
                const auto weighted = state.highPass.process(
                    highPassCoefficients, state.preFilter.process(preFilterCoefficients, static_cast<double>(x)));
                sum += weighted * weighted;
            }
            hopEnergy += state.weight * sum;
        }

        done += run;
        hopPosition += run;
        if (hopPosition >= hopLength)
            finishHop();
    }

    auto peak = 0.0f, interSample = 0.0f;
    for (size_t channel = 0; channel < numChannels; ++channel)
    {
        peak = std::max(peak, channels[channel].samplePeak);
        interSample = std::max(interSample, channels[channel].interSamplePeak);
    }
    samplePeak.store(toDecibels(peak), std::memory_order_relaxed);
    truePeak.store(toDecibels(std::max(peak, interSample)), std::memory_order_relaxed);
}

void LoudnessMeter::finishHop() noexcept
{
    hops[static_cast<size_t>(hopsWritten % shortTermHops)] = hopEnergy / static_cast<double>(hopLength);
    ++hopsWritten;
    hopEnergy = 0.0;
    hopPosition = 0;

    // Mean energy of the newest `count` hops (all hops are the same length, so this is the window's mean square).
    const auto meanOfLast = [this](int count)
    {
        double sum = 0.0;
        for (int back = 0; back < count; ++back)
            sum += hops[static_cast<size_t>((hopsWritten - 1 - back) % shortTermHops)];
        return sum / static_cast<double>(count);
    };

    if (hopsWritten >= momentaryHops)
    {
        const auto energy = meanOfLast(momentaryHops);
        const auto lufs = energyToLufs(energy);
        momentary.store(static_cast<float>(lufs), std::memory_order_relaxed);
        blocks.add(energy, lufs);
    }
    if (hopsWritten >= shortTermHops)
    {
        const auto energy = meanOfLast(shortTermHops);
        const auto lufs = energyToLufs(energy);
        shortTerm.store(static_cast<float>(lufs), std::memory_order_relaxed);
        shortTerms.add(energy, lufs);
    }

    updateGatedMeasurements();
}

void LoudnessMeter::updateGatedMeasurements() noexcept
{
    // Integrated: relative gate 10 LU under the loudness of everything above the absolute gate.
    if (blocks.total > 0)
    {
        const auto gate = energyToLufs(blocks.totalEnergy / static_cast<double>(blocks.total)) + integratedRelativeGate;
        double energy = 0.0;
        std::int64_t count = 0;
        for (auto bin = firstBinAbove(gate); bin < numBins; ++bin)
        {
            energy += blocks.energy[static_cast<size_t>(bin)];
            count += blocks.count[static_cast<size_t>(bin)];
        }
        if (count > 0)
            integrated.store(static_cast<float>(energyToLufs(energy / static_cast<double>(count))),
                             std::memory_order_relaxed);
    }

    // Loudness range: 10th to 95th percentile of the short-term values above a relative gate 20 LU down.
    if (shortTerms.total > 0)
    {
        const auto gate =
            energyToLufs(shortTerms.totalEnergy / static_cast<double>(shortTerms.total)) + rangeRelativeGate;
        const auto first = firstBinAbove(gate);
        std::int64_t count = 0;
        for (auto bin = first; bin < numBins; ++bin)
            count += shortTerms.count[static_cast<size_t>(bin)];

        if (count > 0)
        {
            const auto percentileBin = [&](double fraction)
            {
                // Nearest rank: the smallest value with at least `fraction` of the values at or below it.
                const auto rank = std::max<std::int64_t>(
                    1, static_cast<std::int64_t>(std::ceil(fraction * static_cast<double>(count))));
                std::int64_t seen = 0;
                for (auto bin = first; bin < numBins; ++bin)
                {
                    seen += shortTerms.count[static_cast<size_t>(bin)];
                    if (seen >= rank)
                        return bin;
                }
                return numBins - 1;
            };
            const auto low = binCentre(percentileBin(0.10));
            const auto high = binCentre(percentileBin(0.95));
            range.store(static_cast<float>(std::max(0.0, high - low)), std::memory_order_relaxed);
        }
    }
}

LoudnessMeter::Reading LoudnessMeter::getReading() const noexcept
{
    Reading reading;
    reading.momentaryLufs = momentary.load(std::memory_order_relaxed);
    reading.shortTermLufs = shortTerm.load(std::memory_order_relaxed);
    reading.integratedLufs = integrated.load(std::memory_order_relaxed);
    reading.loudnessRange = range.load(std::memory_order_relaxed);
    reading.truePeakDb = truePeak.load(std::memory_order_relaxed);
    reading.samplePeakDb = samplePeak.load(std::memory_order_relaxed);
    return reading;
}

} // namespace gedit::dsp
