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

#include "DSP/Restoration/Restoration.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <vector>

/** Synthetic signals and helpers shared by the restoration tests (no files). */
namespace gedit::dsp::restorationtests
{

constexpr double testRate = 44100.0;

/** Adds a sinusoid to every channel of `buffer`. */
inline void addSine(juce::AudioBuffer<float>& buffer, double frequency, double amplitude, double phase = 0.0)
{
    const auto omega = 2.0 * juce::MathConstants<double>::pi * frequency / testRate;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* x = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            x[i] += static_cast<float>(amplitude * std::sin(omega * i + phase + 0.3 * ch));
    }
}

/** Adds white noise of the given RMS (uniform, deterministic per seed) to every channel. */
inline void addNoise(juce::AudioBuffer<float>& buffer, double rms, juce::int64 seed)
{
    juce::Random random(seed);
    const auto scale = static_cast<float>(rms * std::sqrt(3.0));
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* x = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            x[i] += scale * (2.0f * random.nextFloat() - 1.0f);
    }
}

/** A music-like signal: a handful of partials away from 50/60 Hz multiples, plus a little noise. */
inline juce::AudioBuffer<float> makeMusicLike(int numChannels, int numSamples, double noiseRms = 0.001,
                                              juce::int64 seed = 1)
{
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    buffer.clear();
    const double partials[][2] = {{233.1, 0.15},  {347.2, 0.1},   {529.7, 0.08}, {811.3, 0.05},
                                  {1237.9, 0.04}, {2311.7, 0.02}, {4187.3, 0.01}};
    for (const auto& partial : partials)
        addSine(buffer, partial[0], partial[1], partial[0] * 0.01);
    addNoise(buffer, noiseRms, seed);
    return buffer;
}

/** Sum of squares of channel `ch` over [start, start + length). */
inline double energyOf(const juce::AudioBuffer<float>& buffer, int ch, int start, int length)
{
    double sum = 0.0;
    const auto* x = buffer.getReadPointer(ch);
    for (int i = start; i < start + length; ++i)
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return sum;
}

/** Sum of squared differences between two buffers' channel `ch` over [start, start + length). */
inline double errorEnergy(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int ch, int start,
                          int length)
{
    double sum = 0.0;
    const auto* x = a.getReadPointer(ch);
    const auto* y = b.getReadPointer(ch);
    for (int i = start; i < start + length; ++i)
    {
        const auto d = static_cast<double>(x[i]) - static_cast<double>(y[i]);
        sum += d * d;
    }
    return sum;
}

inline double toDb(double ratio) { return 10.0 * std::log10(std::max(ratio, 1.0e-30)); }

/** Runs `settings` over `input` through RestorationProcessor::process with in-memory read/write in
    blocks of `blockSize`, returning the output (and the processor's stats in `stats`). */
inline juce::Result render(const RestorationSettings& settings, const juce::AudioBuffer<float>& input,
                           juce::AudioBuffer<float>& output, int blockSize = 65536, bool difference = false,
                           RestorationProcessor::Stats* stats = nullptr)
{
    RestorationProcessor processor(settings, testRate, input.getNumChannels());
    processor.setBlockSize(blockSize);
    processor.setOutputDifference(difference);
    output.setSize(input.getNumChannels(), input.getNumSamples());
    output.clear();

    const auto read = [&input](juce::AudioBuffer<float>& destination, juce::int64 start, int count)
    {
        for (int ch = 0; ch < input.getNumChannels(); ++ch)
            destination.copyFrom(ch, 0, input, ch, static_cast<int>(start), count);
        return juce::Result::ok();
    };
    const auto write = [&output](const juce::AudioBuffer<float>& source, juce::int64 start, int count)
    {
        for (int ch = 0; ch < output.getNumChannels(); ++ch)
            output.copyFrom(ch, static_cast<int>(start), source, ch, 0, count);
        return juce::Result::ok();
    };

    const auto result = processor.process(read, write, input.getNumSamples(), [](float) { return true; });
    if (stats != nullptr)
        *stats = processor.getLastStats();
    return result;
}

/** QualityAssessor::assess over an in-memory buffer. */
inline QualityReport assessBuffer(const juce::AudioBuffer<float>& input)
{
    const auto read = [&input](juce::AudioBuffer<float>& destination, juce::int64 start, int count)
    {
        for (int ch = 0; ch < input.getNumChannels(); ++ch)
            destination.copyFrom(ch, 0, input, ch, static_cast<int>(start), count);
        return juce::Result::ok();
    };
    return QualityAssessor::assess(read, input.getNumSamples(), input.getNumChannels(), testRate,
                                   [](float) { return true; });
}

} // namespace gedit::dsp::restorationtests
