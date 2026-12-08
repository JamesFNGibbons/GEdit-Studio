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

#include "DSP/Restoration/Restoration.h"

#include "DSP/Restoration/ClickDetector.h"
#include "DSP/Restoration/Dehisser.h"
#include "DSP/Restoration/Dehummer.h"
#include "DSP/Restoration/RestorationMath.h"
#include "DSP/Spectral/Stft.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace gedit::dsp
{

using restoration::toSize;

namespace
{

constexpr int readBlock = 65536;
constexpr double cellSeconds = 0.25;
constexpr size_t maxClipRegions = 5000;

// Per-bin level histograms (1 dB steps) and frame-energy histogram (0.5 dB steps).
constexpr double histogramFloorDb = -160.0;
constexpr int binHistogramSteps = 180;
constexpr int energyHistogramSteps = 340;

/** Follows the plateaus at one polarity's running extreme of one channel. Values are given with
    that polarity made positive. When the extreme grows, earlier counts are discarded: clipping
    only happens at the final extreme. */
struct ClipTracker
{
    float level = 0.0f;
    int runLength = 0;
    juce::int64 runStart = 0;
    int runs = 0;
    juce::int64 samples = 0;
    std::vector<std::pair<juce::int64, juce::int64>> regions;

    void endRun()
    {
        if (runLength >= 3)
        {
            ++runs;
            samples += runLength;
            if (regions.size() < maxClipRegions)
                regions.emplace_back(runStart, runStart + runLength);
        }
        runLength = 0;
    }

    void add(float value, juce::int64 position)
    {
        constexpr float tolerance = 1.0e-4f;
        if (value > level * (1.0f + tolerance) + 1.0e-9f)
        {
            level = value;
            runs = 0;
            samples = 0;
            regions.clear();
            runLength = level >= 0.1f ? 1 : 0;
            runStart = position;
            return;
        }
        if (level >= 0.1f && value >= level * (1.0f - tolerance))
        {
            if (runLength == 0)
                runStart = position;
            ++runLength;
        }
        else
        {
            endRun();
        }
    }
};

/** Collects a mono stream into frames of a fixed size. */
struct FrameCollector
{
    std::vector<float> frame;
    int fill = 0;

    explicit FrameCollector(int size) : frame(toSize(size), 0.0f) {}

    /** Adds samples; calls onFrame(frame data) for every complete frame. */
    template <typename Callback>
    void push(const float* data, int count, Callback&& onFrame)
    {
        const int size = static_cast<int>(frame.size());
        int done = 0;
        while (done < count)
        {
            const int n = std::min(size - fill, count - done);
            std::copy(data + done, data + done + n, frame.data() + fill);
            fill += n;
            done += n;
            if (fill == size)
            {
                onFrame(frame.data());
                fill = 0;
            }
        }
    }
};

double meanDb(const std::vector<double>& db, int first, int last)
{
    first = std::max(0, first);
    last = std::min(static_cast<int>(db.size()) - 1, last);
    if (last < first)
        return histogramFloorDb;
    double sum = 0.0;
    for (int i = first; i <= last; ++i)
        sum += db[toSize(i)];
    return sum / (last - first + 1);
}

juce::String formatDb(double value) { return juce::String(juce::roundToInt(value)) + " dB"; }

} // namespace

QualityReport QualityAssessor::assess(
    const std::function<juce::Result(juce::AudioBuffer<float>&, juce::int64 start, int numSamples)>& read,
    juce::int64 totalSamples, int numChannels, double sampleRate, const std::function<bool(float progress)>& keepGoing)
{
    QualityReport report;
    if (totalSamples <= 0 || numChannels <= 0 || !(sampleRate > 0.0))
    {
        report.sourceGuess = "Digital";
        report.findings.push_back("Nothing to assess.");
        return report;
    }

    const auto nyquist = sampleRate * 0.5;

    // Spectral frames (as de-hiss uses), for noise, hiss, bandwidth and holes.
    const int frameSize = Dehisser::getFrameSizeFor(sampleRate);
    const int numBins = frameSize / 2 + 1;
    const auto binHz = sampleRate / frameSize;
    juce::dsp::FFT frameFft(Stft::getFftOrder(frameSize));
    const auto frameWindow = restoration::makePeriodicHann(frameSize);
    std::vector<float> frameBuffer(toSize(2 * frameSize));
    std::vector<double> averagePower(toSize(numBins), 0.0);
    std::vector<int> binHistogram(toSize(numBins * binHistogramSteps), 0);
    std::vector<int> energyHistogram(toSize(energyHistogramSteps), 0);
    int spectralFrames = 0;
    juce::int64 holeBins = 0, holeCandidates = 0;
    const auto noiseNormalisation = 0.375 * frameSize; // E|X|^2 of unit-variance white noise, Hann window

    // Long frames (about 1.5 s) for hum.
    const int humSize = juce::nextPowerOfTwo(restoration::samplesFor(1.4, sampleRate));
    const int humFftSize = 2 * humSize; // 2x zero-padding for precise peak interpolation
    juce::dsp::FFT humFft(Stft::getFftOrder(humFftSize));
    const auto humWindow = restoration::makePeriodicHann(humSize);
    std::vector<float> humBuffer(toSize(2 * humFftSize));
    const auto humBinHz = sampleRate / humFftSize;
    const int humBins = std::min(humFftSize / 2, static_cast<int>(std::ceil(1200.0 / humBinHz)) + 1);
    std::vector<double> humPower(toSize(humBins), 0.0);
    double humTotal = 0.0;
    int humFrames = 0;

    // Click and crackle detectors, per channel, with context carried across blocks.
    ClickDetectorSettings clickSettings;
    clickSettings.order = std::min(64, restoration::scaledFor(24, sampleRate, 12));
    clickSettings.frameSize = restoration::scaledFor(1024, sampleRate, 256);
    clickSettings.threshold = 8.0;
    clickSettings.mergeDistance = restoration::samplesFor(0.001, sampleRate);
    clickSettings.maxLength = restoration::samplesFor(0.020, sampleRate);
    ClickDetectorSettings crackleSettings;
    crackleSettings.order = std::min(48, restoration::scaledFor(16, sampleRate, 8));
    crackleSettings.frameSize = restoration::scaledFor(512, sampleRate, 128);
    crackleSettings.threshold = 4.5;
    crackleSettings.mergeDistance = restoration::scaledFor(3, sampleRate, 1);
    crackleSettings.padding = 1;
    crackleSettings.maxLength = restoration::samplesFor(0.001, sampleRate, 4);
    ClickDetector clickDetector(clickSettings), crackleDetector(crackleSettings);
    const int tail = restoration::scaledFor(4096, sampleRate, 1024);
    const int guard = restoration::scaledFor(1024, sampleRate, 256);
    std::vector<std::vector<float>> clickWork(toSize(numChannels), std::vector<float>(toSize(tail + readBlock), 0.0f));
    std::vector<int> clickCounts(toSize(numChannels), 0), crackleCounts(toSize(numChannels), 0);
    std::vector<ClickRegion> regions;

    const auto cellLength = std::max<juce::int64>(1, static_cast<juce::int64>(cellSeconds * sampleRate));
    std::vector<unsigned char> problemCells(toSize(static_cast<int>((totalSamples + cellLength - 1) / cellLength)), 0);
    const auto markProblem = [&](juce::int64 start, juce::int64 end)
    {
        const auto first = std::max<juce::int64>(0, start) / cellLength;
        const auto last = std::max<juce::int64>(0, end - 1) / cellLength;
        for (auto cell = first; cell <= last && cell < static_cast<juce::int64>(problemCells.size()); ++cell)
            problemCells[static_cast<size_t>(cell)] = 1;
    };

    std::vector<ClipTracker> clipTrackers(toSize(2 * numChannels));
    double dcSum = 0.0, energyLeft = 0.0, energyRight = 0.0, cross = 0.0;

    FrameCollector spectralCollector(frameSize), humCollector(humSize);

    const auto onSpectralFrame = [&](const float* frame)
    {
        auto* b = frameBuffer.data();
        double energy = 0.0;
        for (int n = 0; n < frameSize; ++n)
        {
            energy += static_cast<double>(frame[n]) * static_cast<double>(frame[n]);
            b[n] = frame[n] * frameWindow[toSize(n)];
        }
        std::fill(b + frameSize, b + 2 * frameSize, 0.0f);

        const auto energyDb = restoration::powerToDecibels(energy / frameSize, histogramFloorDb);
        if (energyDb > -150.0)
            ++energyHistogram[toSize(
                std::clamp(static_cast<int>((energyDb - histogramFloorDb) * 2.0), 0, energyHistogramSteps - 1))];

        frameFft.performRealOnlyForwardTransform(b, true);
        auto* average = averagePower.data();
        auto* histogram = binHistogram.data();
        for (int k = 0; k < numBins; ++k)
        {
            const auto re = static_cast<double>(b[2 * k]);
            const auto im = static_cast<double>(b[2 * k + 1]);
            const auto power = re * re + im * im;
            average[k] += power;
            const auto db = restoration::powerToDecibels(power / noiseNormalisation, histogramFloorDb);
            ++histogram[k * binHistogramSteps +
                        std::clamp(static_cast<int>(db - histogramFloorDb), 0, binHistogramSteps - 1)];
        }

        // Spectral holes: bins far below their band's level in an active frame (a lossy-codec tell).
        const int holeLow = static_cast<int>(5000.0 / binHz);
        const int holeHigh = std::min(numBins - 1, static_cast<int>(15000.0 / binHz));
        if (holeHigh > holeLow && energyDb > -70.0)
        {
            double bandMean = 0.0;
            for (int k = holeLow; k <= holeHigh; ++k)
                bandMean += static_cast<double>(b[2 * k]) * b[2 * k] + static_cast<double>(b[2 * k + 1]) * b[2 * k + 1];
            bandMean /= (holeHigh - holeLow + 1);
            if (bandMean > 1.0e-12 * noiseNormalisation)
                for (int k = holeLow; k <= holeHigh; ++k)
                {
                    const auto power =
                        static_cast<double>(b[2 * k]) * b[2 * k] + static_cast<double>(b[2 * k + 1]) * b[2 * k + 1];
                    ++holeCandidates;
                    if (power < 1.0e-5 * bandMean)
                        ++holeBins;
                }
        }
        ++spectralFrames;
    };

    const auto onHumFrame = [&](const float* frame)
    {
        auto* b = humBuffer.data();
        for (int n = 0; n < humSize; ++n)
            b[n] = frame[n] * humWindow[toSize(n)];
        std::fill(b + humSize, b + 2 * humFftSize, 0.0f);
        humFft.performRealOnlyForwardTransform(b, true);
        auto* hp = humPower.data();
        for (int k = 0; k <= humFftSize / 2; ++k)
        {
            const auto power =
                static_cast<double>(b[2 * k]) * b[2 * k] + static_cast<double>(b[2 * k + 1]) * b[2 * k + 1];
            humTotal += power;
            if (k < humBins)
                hp[k] += power;
        }
        ++humFrames;
    };

    juce::AudioBuffer<float> buffer(numChannels, readBlock);
    std::vector<float> mono(toSize(readBlock));
    juce::int64 samplesRead = 0;
    bool cancelled = false;

    for (juce::int64 position = 0; position < totalSamples; position += readBlock)
    {
        const auto count = static_cast<int>(std::min<juce::int64>(readBlock, totalSamples - position));
        if (read(buffer, position, count).failed())
            break;

        auto* m = mono.data();
        std::fill(m, m + count, 0.0f);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* x = buffer.getReadPointer(ch);
            auto& positive = clipTrackers[toSize(2 * ch)];
            auto& negative = clipTrackers[toSize(2 * ch + 1)];
            for (int i = 0; i < count; ++i)
            {
                const auto v = x[i];
                m[i] += v;
                dcSum += static_cast<double>(v);
                positive.add(v, position + i);
                negative.add(-v, position + i);
            }

            // Clicks: detect over a contiguous stream, the window trailing the read by `guard`.
            auto& work = clickWork[toSize(ch)];
            auto* w = work.data();
            std::copy(x, x + count, w + tail);
            const int workLength = tail + count;
            const auto workOrigin = position - tail;
            regions.clear();
            clickDetector.detect(w, workLength, tail - guard, workLength - guard, regions);
            clickCounts[toSize(ch)] += static_cast<int>(regions.size());
            for (const auto& region : regions)
                markProblem(workOrigin + region.start, workOrigin + region.end);
            regions.clear();
            crackleDetector.detect(w, workLength, tail - guard, workLength - guard, regions);
            crackleCounts[toSize(ch)] += static_cast<int>(regions.size());
            std::copy(w + workLength - tail, w + workLength, w);
        }

        if (numChannels >= 2)
        {
            const auto* left = buffer.getReadPointer(0);
            const auto* right = buffer.getReadPointer(1);
            for (int i = 0; i < count; ++i)
            {
                energyLeft += static_cast<double>(left[i]) * left[i];
                energyRight += static_cast<double>(right[i]) * right[i];
                cross += static_cast<double>(left[i]) * right[i];
            }
        }

        const auto scale = 1.0f / static_cast<float>(numChannels);
        for (int i = 0; i < count; ++i)
            m[i] *= scale;
        spectralCollector.push(m, count, onSpectralFrame);
        humCollector.push(m, count, onHumFrame);

        samplesRead = position + count;
        if (keepGoing &&
            !keepGoing(static_cast<float>(static_cast<double>(samplesRead) / static_cast<double>(totalSamples))))
        {
            cancelled = true;
            break;
        }
    }

    // A file shorter than a hum frame still gets one (zero-padded) analysis.
    if (humFrames == 0 && humCollector.fill > 0)
    {
        std::fill(humCollector.frame.begin() + humCollector.fill, humCollector.frame.end(), 0.0f);
        onHumFrame(humCollector.frame.data());
    }

    for (auto& tracker : clipTrackers)
        tracker.endRun();

    const auto seconds = std::max(1.0e-3, static_cast<double>(samplesRead) / sampleRate);
    const auto totalValues = static_cast<double>(std::max<juce::int64>(1, samplesRead)) * numChannels;

    // Clicks and crackle: the worst channel.
    const auto clicks = *std::max_element(clickCounts.begin(), clickCounts.end());
    const auto crackles = *std::max_element(crackleCounts.begin(), crackleCounts.end());
    report.clicksPerMinute = static_cast<float>(clicks / (seconds / 60.0));
    const auto crackleRate = std::max(0.0, (crackles - clicks) / seconds - 5.0);
    report.crackleLevel = static_cast<float>(std::clamp(std::log10(1.0 + crackleRate) / 3.0, 0.0, 1.0));

    // Noise floor: the 10th percentile of frame energies.
    {
        int total = 0;
        for (auto c : energyHistogram)
            total += c;
        report.noiseFloorDb = static_cast<float>(histogramFloorDb);
        int cumulative = 0;
        for (int i = 0; i < energyHistogramSteps && total > 0; ++i)
        {
            cumulative += energyHistogram[toSize(i)];
            if (cumulative * 10 >= total)
            {
                report.noiseFloorDb = static_cast<float>(histogramFloorDb + (i + 0.5) * 0.5);
                break;
            }
        }
    }

    // Per-bin 10th-percentile spectrum (the noise under the music), and the average spectrum in dB.
    std::vector<double> percentileDb(toSize(numBins), histogramFloorDb), averageDb(toSize(numBins), histogramFloorDb);
    if (spectralFrames > 0)
    {
        for (int k = 0; k < numBins; ++k)
        {
            int cumulative = 0;
            const auto* histogram = binHistogram.data() + k * binHistogramSteps;
            for (int i = 0; i < binHistogramSteps; ++i)
            {
                cumulative += histogram[i];
                if (cumulative * 10 >= spectralFrames)
                {
                    percentileDb[toSize(k)] = histogramFloorDb + i + 0.5;
                    break;
                }
            }
            averageDb[toSize(k)] = restoration::powerToDecibels(
                averagePower[toSize(k)] / spectralFrames / noiseNormalisation, histogramFloorDb);
        }
    }

    // Hiss: level and flatness of the noise spectrum from 2 to 12 kHz.
    {
        const int low = static_cast<int>(2000.0 / binHz);
        const int high = std::min(numBins - 1, static_cast<int>(12000.0 / binHz));
        double logSum = 0.0, linearSum = 0.0;
        int n = 0;
        for (int k = low; k <= high; ++k)
        {
            const auto linear = std::pow(10.0, percentileDb[toSize(k)] / 10.0);
            logSum += std::log(linear + 1.0e-30);
            linearSum += linear;
            ++n;
        }
        if (n > 0 && linearSum > 0.0)
        {
            const auto flatness = std::exp(logSum / n) / (linearSum / n);
            const auto hissDb =
                meanDb(percentileDb, static_cast<int>(4000.0 / binHz), static_cast<int>(12000.0 / binHz));
            report.hissLevel = static_cast<float>(std::clamp((hissDb + 100.0) / 40.0, 0.0, 1.0) *
                                                  std::clamp((flatness - 0.2) / 0.6, 0.0, 1.0));
        }
    }

    // Hum.
    if (humFrames > 0)
    {
        for (auto& p : humPower)
            p /= humFrames;
        const auto estimate = Dehummer::analyseSpectrum(humPower.data(), humBins, humBinHz, 0.0, 8, 1000.0);
        if (estimate.baseFrequency > 0.0)
        {
            double power = 0.0;
            for (size_t k = 0; k < estimate.power.size(); ++k)
                if (estimate.prominenceDb[k] >= 10.0)
                    power += estimate.power[k];
            if (power > 0.0)
            {
                report.humFrequency = static_cast<float>(estimate.fundamental);
                report.humLevelDb = static_cast<float>(
                    restoration::powerToDecibels(power / std::max(1.0e-30, humTotal / humFrames), histogramFloorDb));
            }
        }
    }

    // Clipping.
    juce::int64 clippedSamples = 0;
    for (auto& tracker : clipTrackers)
    {
        report.clippedRegions += tracker.runs;
        clippedSamples += tracker.samples;
        for (const auto& region : tracker.regions)
            markProblem(region.first, region.second);
    }
    report.clippedPercent = static_cast<float>(100.0 * static_cast<double>(clippedSamples) / totalValues);

    // Bandwidth: the highest frequency still within 60 dB of the 1-4 kHz level.
    if (spectralFrames > 0)
    {
        const auto reference = meanDb(averageDb, static_cast<int>(1000.0 / binHz), static_cast<int>(4000.0 / binHz));
        const auto threshold = reference - 60.0;
        int cutoff = 0;
        for (int k = numBins - 3; k >= 2; --k)
            if (meanDb(averageDb, k - 2, k + 2) > threshold)
            {
                cutoff = k;
                break;
            }
        const auto fc = cutoff * binHz;
        report.bandwidthHz = static_cast<float>(reference > histogramFloorDb + 1.0 ? fc : 0.0);

        const auto toBin = [binHz](double hz) { return static_cast<int>(hz / binHz); };
        bool steepShelf = false;
        if (fc >= 10000.0 && fc <= std::min(20200.0, nyquist - 1500.0))
        {
            const auto below = meanDb(averageDb, toBin(fc - 1000.0), toBin(fc - 200.0));
            const auto above = meanDb(averageDb, toBin(fc + 200.0), toBin(fc + 1000.0));
            steepShelf = below - above > 30.0;
        }
        const auto holeFraction =
            holeCandidates > 0 ? static_cast<double>(holeBins) / static_cast<double>(holeCandidates) : 0.0;
        report.likelyLossy = steepShelf || (holeFraction > 0.3 && fc < nyquist - 1000.0);
    }

    report.dcOffset = static_cast<float>(dcSum / totalValues);
    report.stereoCorrelation = numChannels >= 2 && energyLeft > 0.0 && energyRight > 0.0
                                   ? static_cast<float>(cross / std::sqrt(energyLeft * energyRight))
                                   : 1.0f;

    // Source guess.
    if (report.clicksPerMinute > 20.0f || report.crackleLevel > 0.3f)
        report.sourceGuess = "Vinyl";
    else if (report.likelyLossy)
        report.sourceGuess = "Lossy MP3";
    else if (report.hissLevel > 0.4f)
        report.sourceGuess = "Tape";
    else
        report.sourceGuess = "Digital";

    // Score and findings.
    double score = 100.0;
    auto& findings = report.findings;
    if (report.clicksPerMinute > 5.0f)
    {
        score -= std::min(25.0, static_cast<double>(report.clicksPerMinute) / 4.0);
        const auto rate = juce::String(juce::roundToInt(report.clicksPerMinute));
        if (report.clicksPerMinute < 30.0f)
            findings.push_back("Clicks: about " + rate + " per minute, light, typical of a well-kept record.");
        else if (report.clicksPerMinute < 150.0f)
            findings.push_back("Clicks: about " + rate + " per minute, typical of worn vinyl.");
        else
            findings.push_back("Clicks: about " + rate + " per minute, heavy, typical of a damaged record.");
    }
    if (report.crackleLevel > 0.15f)
    {
        score -= 20.0 * static_cast<double>(report.crackleLevel);
        findings.push_back(report.crackleLevel > 0.5f ? "Crackle: heavy surface noise."
                                                      : "Crackle: some surface noise, typical of vinyl.");
    }
    if (report.hissLevel > 0.2f)
    {
        score -= 20.0 * static_cast<double>(report.hissLevel);
        findings.push_back("Hiss: a steady noise floor around " + formatDb(report.noiseFloorDb) +
                           "FS, typical of tape or an old transfer.");
    }
    if (report.humFrequency > 0.0f)
    {
        score -= std::clamp((static_cast<double>(report.humLevelDb) + 80.0) / 40.0 * 15.0, 2.0, 15.0);
        findings.push_back("Hum: " + juce::String(report.humFrequency < 55.0f ? 50 : 60) +
                           " Hz mains hum with harmonics, about " + formatDb(-report.humLevelDb) + " below the music.");
    }
    if (report.clippedRegions > 0)
    {
        score -= std::min(20.0, static_cast<double>(report.clippedPercent) * 4.0 + 2.0);
        findings.push_back("Clipping: " + juce::String(report.clippedRegions) + " clipped regions (" +
                           juce::String(report.clippedPercent, 2) + "% of samples).");
    }
    if (report.likelyLossy)
    {
        score -= 10.0;
        findings.push_back("Bandwidth: content stops at about " + juce::String(report.bandwidthHz / 1000.0f, 1) +
                           " kHz, typical of a lossy MP3 or AAC encode.");
    }
    else if (report.bandwidthHz > 0.0f && report.bandwidthHz < 15000.0f)
    {
        score -= 5.0;
        findings.push_back("Bandwidth: content stops at about " + juce::String(report.bandwidthHz / 1000.0f, 1) +
                           " kHz, typical of an old or band-limited source.");
    }
    if (std::abs(report.dcOffset) > 0.01f)
    {
        score -= 5.0;
        findings.push_back("DC offset: " + juce::String(report.dcOffset, 3) + ", worth removing.");
    }
    if (numChannels >= 2 && report.stereoCorrelation > 0.98f)
        findings.push_back("Stereo: nearly mono (correlation " + juce::String(report.stereoCorrelation, 2) + ").");
    else if (numChannels >= 2 && report.stereoCorrelation < 0.0f)
    {
        score -= 5.0;
        findings.push_back("Stereo: the channels are partly out of phase (correlation " +
                           juce::String(report.stereoCorrelation, 2) + ").");
    }
    if (findings.empty())
        findings.push_back("No significant problems found.");
    if (cancelled)
        findings.push_back("Assessment cancelled: these results only cover the part that was read.");
    report.overallScore = static_cast<float>(std::clamp(score, 0.0, 100.0));

    // Problem regions: runs of flagged cells, closer than a second merged.
    const auto cellSecondsActual = static_cast<double>(cellLength) / sampleRate;
    for (size_t i = 0; i < problemCells.size();)
    {
        if (problemCells[i] == 0)
        {
            ++i;
            continue;
        }
        auto j = i + 1;
        while (j < problemCells.size() && problemCells[j] != 0)
            ++j;
        const auto start = static_cast<float>(static_cast<double>(i) * cellSecondsActual);
        const auto end = static_cast<float>(static_cast<double>(j) * cellSecondsActual);
        if (!report.problemRegions.empty() && start - report.problemRegions.back().second < 1.0f)
            report.problemRegions.back().second = end;
        else if (report.problemRegions.size() < 2000)
            report.problemRegions.emplace_back(start, end);
        i = j;
    }

    return report;
}

} // namespace gedit::dsp
