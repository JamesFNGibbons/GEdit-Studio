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

#include "DSP/Spectral/Istft.h"

#include <cmath>

namespace gedit::dsp
{

class IstftTests : public juce::UnitTest
{
public:
    IstftTests() : juce::UnitTest("Istft", "GEdit") {}

    static juce::AudioBuffer<float> makeNoise(int length, juce::int64 seed)
    {
        juce::Random random(seed);
        juce::AudioBuffer<float> buffer(2, length);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < length; ++i)
                buffer.setSample(ch, i, random.nextFloat() * 2.0f - 1.0f);
        return buffer;
    }

    static float maxError(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float worst = 0.0f;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                worst = juce::jmax(worst, std::abs(a.getSample(ch, i) - b.getSample(ch, i)));
        return worst;
    }

    void runTest() override
    {
        beginTest("STFT then iSTFT reconstructs random stereo audio within 1e-5");
        {
            struct Case
            {
                int fftSize, hop, length;
            };
            // The models' settings (RoFormer 2048/441, SCNet 4096/1024 and 4096/512) plus a tiny one;
            // most lengths are not a multiple of the hop.
            const Case cases[] = {
                {2048, 441, 44100 * 2 + 17}, {2048, 512, 30001}, {4096, 1024, 50000}, {4096, 512, 44101},
                {2048, 441, 441 * 20},       {8, 4, 37},         {8, 2, 9},           {2048, 441, 1500}};
            float worstOverall = 0.0f;
            juce::int64 seed = 1;
            for (const auto& c : cases)
            {
                const auto input = makeNoise(c.length, seed++);
                Stft stft(c.fftSize, c.hop);
                Istft istft(c.fftSize, c.hop);
                Spectrogram spectrum;
                stft.process(input, spectrum);

                juce::AudioBuffer<float> output;
                istft.process(spectrum, c.length, output);
                expectEquals(output.getNumChannels(), 2);
                expectEquals(output.getNumSamples(), c.length);

                const auto error = maxError(input, output);
                worstOverall = juce::jmax(worstOverall, error);
                expectLessThan(error, 1.0e-5f,
                               "n_fft " + juce::String(c.fftSize) + ", hop " + juce::String(c.hop) + ", length " +
                                   juce::String(c.length));
            }
            logMessage("Worst STFT -> iSTFT reconstruction error: " + juce::String(worstOverall, 9) + " (" +
                       juce::String(juce::Decibels::gainToDecibels(worstOverall, -300.0f), 1) + " dB)");
        }

        beginTest("A longer requested length is padded with zeros, a shorter one truncated");
        {
            const auto input = makeNoise(1000, 99);
            Stft stft(256, 64);
            Istft istft(256, 64);
            Spectrogram spectrum;
            stft.process(input, spectrum);

            juce::AudioBuffer<float> longer;
            // The iSTFT holds n_fft/2 + hop*(frames-1) samples past the start: 128 + 64*15 = 1088.
            istft.process(spectrum, 1200, longer);
            expectEquals(longer.getNumSamples(), 1200);
            for (int i = 0; i < 1000; ++i)
                expectWithinAbsoluteError(longer.getSample(0, i), input.getSample(0, i), 1.0e-5f);
            for (int i = 1088; i < 1200; ++i)
                expectEquals(longer.getSample(1, i), 0.0f);

            juce::AudioBuffer<float> shorter;
            istft.process(spectrum, 500, shorter);
            expectEquals(shorter.getNumSamples(), 500);
            for (int i = 0; i < 500; ++i)
                expectWithinAbsoluteError(shorter.getSample(1, i), input.getSample(1, i), 1.0e-5f);
        }

        beginTest("Hand-made spectrum: one DC frame inverts to the expected constant");
        {
            // A single all-ones frame of n_fft 8 is w[n] * 1, whose DFT is 4 at DC and -2 in bin 1. Its
            // inverse times the window, over the squared-window envelope, gives 1 wherever w != 0.
            Spectrogram spectrum;
            spectrum.setSize(1, 5, 1);
            spectrum.data[spectrum.indexOf(0, 0, 0)] = 4.0f;
            spectrum.data[spectrum.indexOf(0, 1, 0)] = -2.0f;

            Istft istft(8, 4);
            juce::AudioBuffer<float> out;
            istft.process(spectrum, 4, out);
            // Output sample i is frame sample i + 4; w[4..7] are all non-zero.
            for (int i = 0; i < 4; ++i)
                expectWithinAbsoluteError(out.getSample(0, i), 1.0f, 1.0e-6f);
        }
    }
};

static IstftTests istftTests;

} // namespace gedit::dsp
