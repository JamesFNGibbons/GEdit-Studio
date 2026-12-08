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

#include "DSP/Mastering/MasteringAnalysis.h"

#include "DSP/Mastering/LinkwitzRiley.h"
#include "DSP/Mastering/LoudnessMeter.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace gedit::dsp
{

namespace
{
constexpr int chunkSize = 4096;
constexpr int fftOrder = 14;
constexpr int fftSize = 1 << fftOrder;
constexpr double lowEndFrequency = 150.0;
constexpr float clipLevel = 0.999f;
constexpr int clipRun = 3;
constexpr float loudnessShare = 0.7f; // of the progress; the spectrum takes the rest

float powerToDb(double power) noexcept
{
    return power > 1.0e-10 ? static_cast<float>(10.0 * std::log10(power)) : -100.0f;
}

float correlationOf(double sumLR, double sumLL, double sumRR) noexcept
{
    const auto denominator = std::sqrt(sumLL * sumRR);
    return denominator > 1.0e-20 ? static_cast<float>(std::clamp(sumLR / denominator, -1.0, 1.0)) : 1.0f;
}

/** Counts clipped runs on one channel. */
struct ClipCounter
{
    int runLength = 0;
    bool counted = false;

    bool next(float x) noexcept
    {
        const auto magnitude = std::abs(x);
        if (magnitude < clipLevel)
        {
            runLength = 0;
            counted = false;
            return false;
        }
        ++runLength;
        if (!counted && (runLength >= clipRun || magnitude > 1.0f))
        {
            counted = true;
            return true;
        }
        return false;
    }
};
} // namespace

double MasteringAnalysis::spectrumBandCentre(int band) noexcept
{
    return 1000.0 * std::pow(2.0, static_cast<double>(band - 17) / 3.0);
}

MasteringAnalysis::Report MasteringAnalysis::analyse(const juce::AudioBuffer<float>& audio, double sampleRate,
                                                     std::function<bool(float progress)> keepGoing)
{
    Report report;
    report.spectrumDb.fill(-100.0f);

    const auto numChannels = audio.getNumChannels();
    const auto numSamples = audio.getNumSamples();
    const auto stillGoing = [&keepGoing](float progress) { return !keepGoing || keepGoing(progress); };

    if (sampleRate <= 0.0 || numChannels <= 0 || numSamples <= 0)
    {
        report.completed = stillGoing(1.0f);
        return report;
    }
    report.durationSeconds = static_cast<double>(numSamples) / sampleRate;

    //==================================================================================================================
    // Pass 1: loudness, peaks, RMS, stereo image and clipping.
    LoudnessMeter meter;
    meter.prepare(sampleRate, chunkSize, numChannels);

    LinkwitzRiley4 lowEnd;
    lowEnd.setFrequency(sampleRate, lowEndFrequency);
    std::array<LinkwitzRiley4State, 2> lowEndStates{};
    std::vector<ClipCounter> clips(static_cast<size_t>(numChannels));

    double sumSquares = 0.0;
    double sumLR = 0.0, sumLL = 0.0, sumRR = 0.0, midEnergy = 0.0, sideEnergy = 0.0;
    double lowLR = 0.0, lowLL = 0.0, lowRR = 0.0;
    const auto stereo = numChannels >= 2;

    juce::AudioBuffer<float> chunk(numChannels, chunkSize);
    for (int start = 0; start < numSamples; start += chunkSize)
    {
        if (!stillGoing(loudnessShare * static_cast<float>(start) / static_cast<float>(numSamples)))
            return report;

        const auto length = std::min(chunkSize, numSamples - start);
        for (int channel = 0; channel < numChannels; ++channel)
        {
            chunk.copyFrom(channel, 0, audio, channel, start, length);
            const auto* data = audio.getReadPointer(channel, start);
            auto& counter = clips[static_cast<size_t>(channel)];
            for (int i = 0; i < length; ++i)
            {
                const auto x = static_cast<double>(data[i]);
                sumSquares += x * x;
                if (counter.next(data[i]))
                    ++report.clipCount;
            }
        }
        meter.process(chunk, length);
        const auto reading = meter.getReading();
        report.maxMomentaryLufs = std::max(report.maxMomentaryLufs, reading.momentaryLufs);
        report.maxShortTermLufs = std::max(report.maxShortTermLufs, reading.shortTermLufs);

        if (stereo)
        {
            const auto* left = audio.getReadPointer(0, start);
            const auto* right = audio.getReadPointer(1, start);
            for (int i = 0; i < length; ++i)
            {
                const auto l = static_cast<double>(left[i]);
                const auto r = static_cast<double>(right[i]);
                sumLR += l * r;
                sumLL += l * l;
                sumRR += r * r;
                midEnergy += (l + r) * (l + r);
                sideEnergy += (l - r) * (l - r);

                double lowLeft = 0.0, lowRight = 0.0, unused = 0.0;
                lowEndStates[0].split(lowEnd, l, lowLeft, unused);
                lowEndStates[1].split(lowEnd, r, lowRight, unused);
                lowLR += lowLeft * lowRight;
                lowLL += lowLeft * lowLeft;
                lowRR += lowRight * lowRight;
            }
        }
    }

    const auto reading = meter.getReading();
    report.integratedLufs = reading.integratedLufs;
    report.loudnessRange = reading.loudnessRange;
    report.truePeakDb = reading.truePeakDb;
    report.samplePeakDb = reading.samplePeakDb;
    report.rmsDb = powerToDb(sumSquares / (static_cast<double>(numSamples) * static_cast<double>(numChannels)));
    report.crestFactorDb = report.rmsDb > -100.0f ? report.samplePeakDb - report.rmsDb : 0.0f;
    report.plrDb = report.integratedLufs > -100.0f ? report.truePeakDb - report.integratedLufs : 0.0f;
    if (stereo)
    {
        report.correlation = correlationOf(sumLR, sumLL, sumRR);
        report.lowEndCorrelation = correlationOf(lowLR, lowLL, lowRR);
        const auto total = midEnergy + sideEnergy;
        report.width = total > 1.0e-20 ? static_cast<float>(sideEnergy / total) : 0.0f;
    }

    //==================================================================================================================
    // Pass 2: the average 1/3-octave spectrum of the channel average (Hann window, 50 % overlap).
    juce::dsp::FFT fft(fftOrder);
    std::vector<float> window(static_cast<size_t>(fftSize));
    double windowEnergy = 0.0;
    for (size_t i = 0; i < window.size(); ++i)
    {
        const auto w =
            0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(fftSize));
        window[i] = static_cast<float>(w);
        windowEnergy += w * w;
    }

    std::vector<float> frame(static_cast<size_t>(2 * fftSize));
    std::vector<double> power(static_cast<size_t>(fftSize / 2 + 1), 0.0);
    const auto hop = fftSize / 2;
    const auto channelScale = 1.0f / static_cast<float>(numChannels);
    int frames = 0;
    for (int start = 0; start == 0 || start + fftSize <= numSamples; start += hop)
    {
        if (!stillGoing(loudnessShare +
                        (1.0f - loudnessShare) * static_cast<float>(start) / static_cast<float>(numSamples)))
            return report;

        std::fill(frame.begin(), frame.end(), 0.0f);
        const auto length = std::min(fftSize, numSamples - start);
        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* data = audio.getReadPointer(channel, start);
            for (int i = 0; i < length; ++i)
                frame[static_cast<size_t>(i)] += data[i] * channelScale;
        }
        for (size_t i = 0; i < window.size(); ++i)
            frame[i] *= window[i];

        fft.performFrequencyOnlyForwardTransform(frame.data(), true);
        for (size_t bin = 0; bin < power.size(); ++bin)
        {
            const auto magnitude = static_cast<double>(frame[bin]);
            power[bin] += magnitude * magnitude;
        }
        ++frames;
    }

    // Parseval: twice the positive-frequency energy over N * sum(w^2) is the mean square of that part of the signal.
    const auto scale = 2.0 / (static_cast<double>(fftSize) * windowEnergy * static_cast<double>(std::max(1, frames)));
    const auto binWidth = sampleRate / static_cast<double>(fftSize);
    const auto edge = std::pow(2.0, 1.0 / 6.0);
    for (int band = 0; band < numSpectrumBands; ++band)
    {
        const auto centre = spectrumBandCentre(band);
        const auto lower = centre / edge, upper = centre * edge;
        if (lower >= sampleRate * 0.5)
            continue;
        double bandPower = 0.0;
        for (size_t bin = 1; bin < power.size(); ++bin)
        {
            const auto frequency = static_cast<double>(bin) * binWidth;
            if (frequency >= lower && frequency < upper)
                bandPower += power[bin];
        }
        report.spectrumDb[static_cast<size_t>(band)] = std::max(-100.0f, powerToDb(bandPower * scale));
    }

    report.completed = stillGoing(1.0f);
    return report;
}

} // namespace gedit::dsp
