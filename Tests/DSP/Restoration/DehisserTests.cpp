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

#include "DSP/Restoration/Restoration.h"
#include "DSP/Restoration/RestorationMath.h"
#include "RestorationTestSignals.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <vector>

namespace gedit::dsp
{

class DehisserTests : public juce::UnitTest
{
public:
    DehisserTests() : juce::UnitTest("Dehisser", "GEdit") {}

    /** Power in [lowHz, highHz] of x[0, 2^17), Hann-windowed. */
    static double bandPower(const float* x, double lowHz, double highHz)
    {
        constexpr int order = 17;
        constexpr int size = 1 << order;
        juce::dsp::FFT fft(order);
        std::vector<float> data(static_cast<size_t>(2 * size), 0.0f);
        const auto window = restoration::makePeriodicHann(size);
        for (int i = 0; i < size; ++i)
            data[static_cast<size_t>(i)] = x[i] * window[static_cast<size_t>(i)];
        fft.performRealOnlyForwardTransform(data.data(), true);
        const auto binHz = restorationtests::testRate / size;
        double sum = 0.0;
        for (int k = static_cast<int>(lowHz / binHz); k <= static_cast<int>(highHz / binHz); ++k)
        {
            const auto re = static_cast<double>(data[static_cast<size_t>(2 * k)]);
            const auto im = static_cast<double>(data[static_cast<size_t>(2 * k + 1)]);
            sum += re * re + im * im;
        }
        return sum;
    }

    void runTest() override
    {
        using namespace restorationtests;

        beginTest("Lowers a -50 dBFS hiss floor by 10 dB at strength 0.7 and keeps the tone within 0.5 dB");
        {
            const int length = static_cast<int>(8.0 * testRate);
            juce::AudioBuffer<float> input(1, length);
            input.clear();
            addSine(input, 1000.0, 0.5);
            addNoise(input, restoration::decibelsToGain(-50.0), 11);

            RestorationSettings settings;
            settings.dehiss.enabled = true;
            settings.dehiss.strength = 0.7f;
            juce::AudioBuffer<float> output;
            expect(render(settings, input, output).wasOk());

            const int start = static_cast<int>(3.0 * testRate);
            const auto noiseBefore = bandPower(input.getReadPointer(0, start), 2000.0, 15000.0);
            const auto noiseAfter = bandPower(output.getReadPointer(0, start), 2000.0, 15000.0);
            const auto reduction = toDb(noiseBefore / noiseAfter);
            logMessage("Noise floor lowered by " + juce::String(reduction, 1) + " dB");
            expectGreaterOrEqual(reduction, 10.0);

            const int span = 1 << 17;
            const auto toneBefore =
                restoration::measureToneAmplitude(input.getReadPointer(0, start), span, 1000.0, testRate);
            const auto toneAfter =
                restoration::measureToneAmplitude(output.getReadPointer(0, start), span, 1000.0, testRate);
            expectWithinAbsoluteError(20.0 * std::log10(toneAfter / toneBefore), 0.0, 0.5);
        }

        beginTest("A learned noise profile works too");
        {
            const int length = static_cast<int>(6.0 * testRate);
            juce::AudioBuffer<float> input(1, length), noise(1, static_cast<int>(testRate));
            input.clear();
            noise.clear();
            addSine(input, 1000.0, 0.5);
            addNoise(input, restoration::decibelsToGain(-50.0), 21);
            addNoise(noise, restoration::decibelsToGain(-50.0), 22);

            Dehisser dehisser(0.7f, true, testRate, 1);
            dehisser.setNoiseProfile(noise);
            juce::AudioBuffer<float> output(input);
            dehisser.process(output.getArrayOfWritePointers(), length);
            const int latency = dehisser.getLatencySamples();
            const int start = static_cast<int>(2.0 * testRate);
            const auto noiseBefore = bandPower(input.getReadPointer(0, start), 2000.0, 15000.0);
            const auto noiseAfter = bandPower(output.getReadPointer(0, start + latency), 2000.0, 15000.0);
            expectGreaterOrEqual(toDb(noiseBefore / noiseAfter), 10.0);
        }

        beginTest("Silence in, silence out");
        {
            juce::AudioBuffer<float> silent(2, 50000);
            silent.clear();
            RestorationSettings settings;
            settings.dehiss.enabled = true;
            settings.dehiss.strength = 1.0f;
            juce::AudioBuffer<float> output;
            expect(render(settings, silent, output).wasOk());
            expectLessOrEqual(output.getMagnitude(0, 50000), 0.0f);
        }
    }
};

static DehisserTests dehisserTests;

} // namespace gedit::dsp
