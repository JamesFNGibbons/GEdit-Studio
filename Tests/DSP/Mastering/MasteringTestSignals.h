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

#include "DSP/Framework/Effect.h"
#include "DSP/Mastering/TruePeakDetector.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

namespace gedit::dsp::masteringtest
{

/** Synthetic signals and measurements shared by the mastering tests. Test thread. */

inline void processInBlocks(Effect& effect, juce::AudioBuffer<float>& buffer, int blockSize)
{
    for (int start = 0; start < buffer.getNumSamples(); start += blockSize)
    {
        const auto length = std::min(blockSize, buffer.getNumSamples() - start);
        auto block =
            juce::dsp::AudioBlock<float>(buffer).getSubBlock(static_cast<size_t>(start), static_cast<size_t>(length));
        effect.process(juce::dsp::ProcessContextReplacing<float>(block));
    }
}

/** A sine of peak `amplitude` on every channel. `phase` in radians. */
inline juce::AudioBuffer<float> sine(int numChannels, int numSamples, double frequency, double amplitude,
                                     double sampleRate, double phase = 0.0)
{
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto value = static_cast<float>(
            amplitude * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / sampleRate + phase));
        for (int channel = 0; channel < numChannels; ++channel)
            buffer.setSample(channel, i, value);
    }
    return buffer;
}

/** A square wave of `amplitude` (every sample is exactly +/- amplitude). */
inline juce::AudioBuffer<float> square(int numChannels, int numSamples, int periodSamples, float amplitude)
{
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    for (int i = 0; i < numSamples; ++i)
        for (int channel = 0; channel < numChannels; ++channel)
            buffer.setSample(channel, i, (i % periodSamples) < periodSamples / 2 ? amplitude : -amplitude);
    return buffer;
}

/** Uniform white noise in [-amplitude, amplitude], independent per channel. */
inline juce::AudioBuffer<float> noise(int numChannels, int numSamples, float amplitude, juce::int64 seed = 1234)
{
    juce::Random random(seed);
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    for (int channel = 0; channel < numChannels; ++channel)
        for (int i = 0; i < numSamples; ++i)
            buffer.setSample(channel, i, (random.nextFloat() * 2.0f - 1.0f) * amplitude);
    return buffer;
}

/** RMS of samples [start, end) of one channel, in dB. */
inline double rmsDb(const juce::AudioBuffer<float>& buffer, int channel, int start, int end)
{
    double sum = 0.0;
    for (int i = start; i < end; ++i)
    {
        const auto x = static_cast<double>(buffer.getSample(channel, i));
        sum += x * x;
    }
    const auto meanSquare = sum / static_cast<double>(std::max(1, end - start));
    return 10.0 * std::log10(std::max(meanSquare, 1.0e-30));
}

/** Largest |sample| of [start, end) of one channel, in dB. */
inline double peakDb(const juce::AudioBuffer<float>& buffer, int channel, int start, int end)
{
    float peak = 0.0f;
    for (int i = start; i < end; ++i)
        peak = std::max(peak, std::abs(buffer.getSample(channel, i)));
    return 20.0 * std::log10(std::max(static_cast<double>(peak), 1.0e-15));
}

/** BS.1770 4x true peak of the whole buffer (all channels), in dB. */
inline double truePeakDb(const juce::AudioBuffer<float>& buffer)
{
    float peak = 0.0f;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        TruePeakDetector detector;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            peak = std::max(peak, detector.process(buffer.getSample(channel, i)));
        for (int i = 0; i < TruePeakDetector::tapsPerPhase; ++i) // flush the tail
            peak = std::max(peak, detector.process(0.0f));
    }
    return 20.0 * std::log10(std::max(static_cast<double>(peak), 1.0e-15));
}

/** True if both buffers hold exactly the same bits. */
inline bool identical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        if (std::memcmp(a.getReadPointer(channel), b.getReadPointer(channel),
                        sizeof(float) * static_cast<size_t>(a.getNumSamples())) != 0)
            return false;
    return true;
}

/** True if any sample is NaN or infinite. */
inline bool hasNonFinite(const juce::AudioBuffer<float>& buffer)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (!std::isfinite(buffer.getSample(channel, i)))
                return true;
    return false;
}

} // namespace gedit::dsp::masteringtest
