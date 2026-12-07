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

#include "DSP/Analysis/FeatureExtractor.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace gedit::dsp::analysis
{

namespace
{

constexpr int fluxFftOrder = 10;   // 1024-point frames, ~93 ms at 11 kHz
constexpr int fluxHop = 128;       // ~86 frames per second
constexpr int chromaFftOrder = 12; // 4096-point frames, ~2.7 Hz resolution at 11 kHz
constexpr int chromaHop = 2048;
constexpr int levelWindowBlocks = 8; // the attack envelope compares RMS over 8 blocks (~23 ms)
constexpr double lowBandHz = 150.0;
constexpr double chromaLowHz = 95.0;    // below this, semitones are narrower than two FFT bins
constexpr double chromaHighHz = 2100.0; // above this, harmonics and noise dominate
constexpr int inputChunk = 16384;

std::vector<float> makeHannWindow(size_t size)
{
    std::vector<float> window(size);
    for (size_t i = 0; i < size; ++i)
        window[i] = static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi *
                                                            static_cast<double>(i) / static_cast<double>(size)));
    return window;
}

/** Holds the most recent `size` samples and reports when `hop` new ones have arrived. */
class FrameRing
{
public:
    FrameRing(size_t size, size_t hopSize) : samples(size, 0.0f), hop(hopSize) {}

    bool push(float sample) noexcept
    {
        samples[writePos] = sample;
        writePos = (writePos + 1) % samples.size();
        if (++sinceLastFrame < hop)
            return false;
        sinceLastFrame = 0;
        return true;
    }

    /** Copies the frame, oldest sample first, multiplied by `window`. */
    void copyWindowed(float* dest, const std::vector<float>& window) const noexcept
    {
        const auto size = samples.size();
        for (size_t i = 0; i < size; ++i)
            dest[i] = samples[(writePos + i) % size] * window[i];
    }

    size_t size() const noexcept { return samples.size(); }

private:
    std::vector<float> samples;
    size_t writePos = 0;
    size_t hop;
    size_t sinceLastFrame = 0;
};

/** Spectral flux on a log-magnitude spectrum. */
class FluxAnalyser
{
public:
    FluxAnalyser() : fft(fluxFftOrder), ring(size_t{1} << fluxFftOrder, fluxHop)
    {
        const auto size = ring.size();
        window = makeHannWindow(size);
        buffer.resize(size * 2);
        previous.resize(size / 2 + 1, 0.0f);
    }

    void push(float sample, std::vector<float>& flux)
    {
        if (!ring.push(sample))
            return;

        const auto size = ring.size();
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        ring.copyWindowed(buffer.data(), window);
        fft.performFrequencyOnlyForwardTransform(buffer.data(), true);

        // Magnitudes scaled so a full-scale sine reads about 1, then log-compressed so quiet and loud onsets
        // both count.
        const auto scale = 100.0f * 4.0f / static_cast<float>(size);
        double sum = 0.0;
        for (size_t bin = 1; bin <= size / 2; ++bin)
        {
            const auto level = std::log1p(scale * buffer[bin]);
            sum += std::max(0.0f, level - previous[bin]);
            previous[bin] = level;
        }
        flux.push_back(static_cast<float>(sum));
    }

private:
    juce::dsp::FFT fft;
    FrameRing ring;
    std::vector<float> window, buffer, previous;
};

/** Folds STFT magnitudes into 12 pitch classes (A4 = 440 Hz). */
class ChromaAnalyser
{
public:
    explicit ChromaAnalyser(double sampleRate) : fft(chromaFftOrder), ring(size_t{1} << chromaFftOrder, chromaHop)
    {
        const auto size = ring.size();
        window = makeHannWindow(size);
        buffer.resize(size * 2);

        for (size_t bin = 1; bin <= size / 2; ++bin)
        {
            const auto hz = static_cast<double>(bin) * sampleRate / static_cast<double>(size);
            if (hz < chromaLowHz || hz > chromaHighHz)
                continue;
            const auto midi = 69.0 + 12.0 * std::log2(hz / 440.0);
            const auto nearest = std::round(midi);
            const auto deviation = midi - nearest;
            const auto weight = std::pow(std::cos(juce::MathConstants<double>::pi * deviation), 2.0);
            const auto pitchClass = ((static_cast<int>(nearest) % 12) + 12) % 12;
            bins.push_back({bin, static_cast<size_t>(pitchClass), static_cast<float>(weight)});
        }
    }

    void push(float sample, AnalysisFeatures& features)
    {
        if (!ring.push(sample))
            return;

        std::fill(buffer.begin(), buffer.end(), 0.0f);
        ring.copyWindowed(buffer.data(), window);
        fft.performFrequencyOnlyForwardTransform(buffer.data(), true);

        for (const auto& entry : bins)
            features.chroma[entry.pitchClass] += static_cast<double>(entry.weight * buffer[entry.bin]);
        ++features.chromaFrames;
    }

private:
    struct BinMapping
    {
        size_t bin;
        size_t pitchClass;
        float weight;
    };

    juce::dsp::FFT fft;
    FrameRing ring;
    std::vector<float> window, buffer;
    std::vector<BinMapping> bins;
};

/** Consumes decimated samples and builds the envelopes. */
class DecimatedStream
{
public:
    DecimatedStream(AnalysisFeatures& out) : features(out), chroma(out.analysisSampleRate)
    {
        const auto coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass(out.analysisSampleRate, lowBandHz);
        for (auto& filter : lowPass)
            filter.coefficients = coefficients;
    }

    void push(float sample)
    {
        auto low = sample;
        for (auto& filter : lowPass)
            low = filter.processSample(low);

        fullSum += static_cast<double>(sample) * sample;
        lowSum += static_cast<double>(low) * low;
        if (++inBlock == features.blockSize)
        {
            const auto size = static_cast<double>(features.blockSize);
            features.blockEnergy.push_back(static_cast<float>(fullSum / size));
            features.lowBandEnergy.push_back(static_cast<float>(lowSum / size));
            fullSum = lowSum = 0.0;
            inBlock = 0;
        }

        flux.push(sample, features.spectralFlux);
        chroma.push(sample, features);
    }

private:
    AnalysisFeatures& features;
    std::array<juce::dsp::IIR::Filter<float>, 2> lowPass;
    FluxAnalyser flux;
    ChromaAnalyser chroma;
    double fullSum = 0.0, lowSum = 0.0;
    int inBlock = 0;
};

void finishEnvelopes(AnalysisFeatures& features)
{
    const auto& energy = features.blockEnergy;
    const auto count = energy.size();

    features.attack.assign(count, 0.0f);
    double windowSum = 0.0;
    float previousLevel = 0.0f;
    for (size_t j = 0; j < count; ++j)
    {
        windowSum += static_cast<double>(energy[j]);
        if (j >= static_cast<size_t>(levelWindowBlocks))
            windowSum -= static_cast<double>(energy[j - static_cast<size_t>(levelWindowBlocks)]);
        const auto level = static_cast<float>(std::sqrt(std::max(0.0, windowSum) / levelWindowBlocks));
        features.attack[j] = std::max(0.0f, level - previousLevel);
        previousLevel = level;
    }

    if (count == 0)
        return;

    auto sorted = energy;
    const auto percentile = static_cast<std::ptrdiff_t>(static_cast<double>(count - 1) * 0.99);
    std::nth_element(sorted.begin(), sorted.begin() + percentile, sorted.end());
    features.referenceEnergy = sorted[static_cast<size_t>(percentile)];
    features.isSilent = features.referenceEnergy < 1.0e-9f;

    const auto audible = features.referenceEnergy * 1.0e-3f;
    const auto first = std::find_if(energy.begin(), energy.end(), [audible](float e) { return e > audible; });
    features.audibleStartSeconds = features.blockTime(static_cast<double>(std::distance(energy.begin(), first)));
}

} // namespace

std::optional<AnalysisFeatures> FeatureExtractor::extract(const juce::AudioBuffer<float>& audio, double sampleRate,
                                                          const std::atomic<bool>* shouldCancel,
                                                          std::atomic<float>* progress) const
{
    const auto numChannels = audio.getNumChannels();
    const auto numSamples = audio.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0 || !(sampleRate > 0.0))
        return std::nullopt;

    const auto factor = std::max(1, static_cast<int>(std::floor(sampleRate / options.targetSampleRate + 1.0e-9)));

    AnalysisFeatures features;
    features.sourceSampleRate = sampleRate;
    features.analysisSampleRate = sampleRate / factor;
    features.durationSeconds = numSamples / sampleRate;
    features.blockRate = features.analysisSampleRate / features.blockSize;
    features.fluxFrameRate = features.analysisSampleRate / fluxHop;

    const auto expectedDecimated = static_cast<size_t>(numSamples / factor + 1);
    features.blockEnergy.reserve(expectedDecimated / static_cast<size_t>(features.blockSize) + 1);
    features.lowBandEnergy.reserve(features.blockEnergy.capacity());
    features.spectralFlux.reserve(expectedDecimated / fluxHop + 1);

    std::vector<juce::dsp::IIR::Filter<float>> antiAlias;
    if (factor > 1)
    {
        const auto cutoff = static_cast<float>(0.4 * features.analysisSampleRate);
        for (auto& coefficients :
             juce::dsp::FilterDesign<float>::designIIRLowpassHighOrderButterworthMethod(cutoff, sampleRate, 8))
            antiAlias.emplace_back(coefficients);
    }

    DecimatedStream stream(features);
    std::vector<float> mono(static_cast<size_t>(inputChunk));
    const auto channelGain = 1.0f / static_cast<float>(numChannels);
    int phase = 0;

    for (int start = 0; start < numSamples; start += inputChunk)
    {
        if (shouldCancel != nullptr && shouldCancel->load(std::memory_order_relaxed))
            return std::nullopt;

        const auto count = std::min(inputChunk, numSamples - start);
        std::fill_n(mono.begin(), count, 0.0f);
        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = audio.getReadPointer(channel, start);
            for (int i = 0; i < count; ++i)
                mono[static_cast<size_t>(i)] += source[i] * channelGain;
        }

        for (int i = 0; i < count; ++i)
        {
            auto sample = mono[static_cast<size_t>(i)];
            for (auto& filter : antiAlias)
                sample = filter.processSample(sample);
            if (phase == 0)
                stream.push(sample);
            if (++phase == factor)
                phase = 0;
        }

        if (progress != nullptr)
            progress->store(options.progressScale * static_cast<float>(start + count) / static_cast<float>(numSamples),
                            std::memory_order_relaxed);
    }

    finishEnvelopes(features);
    return features;
}

} // namespace gedit::dsp::analysis
