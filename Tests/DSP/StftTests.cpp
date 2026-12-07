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

#include "DSP/Spectral/Stft.h"

#include "DSP/Primitives/Reflect.h"

#include <cmath>
#include <complex>

namespace gedit::dsp
{

class StftTests : public juce::UnitTest
{
public:
    StftTests() : juce::UnitTest("Stft", "GEdit") {}

    void runTest() override
    {
        beginTest("Reflect indexing matches numpy/torch reflect padding");
        {
            // x = [a b c d]: reflect-padding by 3 gives [d c b | a b c d | c b a].
            const int expected[] = {3, 2, 1, 0, 1, 2, 3, 2, 1, 0};
            for (int i = -3; i <= 6; ++i)
                expectEquals(reflectIndex(i, 4), expected[i + 3]);
            expectEquals(reflectIndex(-5, 1), 0);
        }

        beginTest("The window is torch.hann_window's periodic Hann");
        {
            const auto w = Stft::makePeriodicHann(8);
            const double expected[] = {0.0, 0.1464466094, 0.5, 0.8535533906, 1.0, 0.8535533906, 0.5, 0.1464466094};
            for (int n = 0; n < 8; ++n)
                expectWithinAbsoluteError(w[static_cast<size_t>(n)], expected[n], 1.0e-9);
        }

        beginTest("Frame count and shape follow torch.stft with center=True");
        {
            Stft stft(2048, 441);
            expectEquals(stft.getNumBins(), 1025);
            expectEquals(stft.getNumFrames(441 * 10), 11);
            expectEquals(stft.getNumFrames(441 * 10 + 440), 11);
            expectEquals(stft.getNumFrames(352800), 801); // 8 s at 44.1 kHz: MSST's RoFormer chunk

            juce::AudioBuffer<float> input(2, 5000);
            input.clear();
            Spectrogram out;
            stft.process(input, out);
            expectEquals(out.numChannels, 2);
            expectEquals(out.numBins, 1025);
            expectEquals(out.numFrames, 1 + 5000 / 441);
            expectEquals(static_cast<int>(out.data.size()), 2 * 1025 * out.numFrames * 2);
        }

        beginTest("Golden values computed by hand: n_fft 8, hop 4, x = 1..8");
        {
            // Reflect-padded by 4: [5 4 3 2 | 1 2 3 4 5 6 7 8 | 7 6 5 4]; frames start at 0, 4 and 8.
            // Each value is sum_n w[n] frame[n] e^{-2 pi i k n / 8}; frame 0 is symmetric about its
            // centre, so its spectrum is real. In closed form bin 0 is 10 - sqrt(2), 20 and 25 + sqrt(2);
            // the rest are written to 6 places.
            const std::complex<double> expected[3][5] = {
                {{8.585786, 0.0}, {-2.585786, 0.0}, {-2.0, 0.0}, {0.585786, 0.0}, {-0.585786, 0.0}},
                {{20.0, 0.0}, {-10.0, 3.828427}, {0.0, -0.828427}, {0.0, -0.171573}, {0.0, 0.0}},
                {{26.414214, 0.0}, {-14.414214, -2.414214}, {1.0, 1.414214}, {0.414214, -0.414214}, {-0.414214, 0.0}},
            };

            juce::AudioBuffer<float> input(1, 8);
            for (int i = 0; i < 8; ++i)
                input.setSample(0, i, static_cast<float>(i + 1));

            Stft stft(8, 4);
            Spectrogram out;
            stft.process(input, out);
            expectEquals(out.numFrames, 3);
            expectEquals(out.numBins, 5);
            for (int frame = 0; frame < 3; ++frame)
                for (int bin = 0; bin < 5; ++bin)
                {
                    expectWithinAbsoluteError(static_cast<double>(out.real(0, bin, frame)), expected[frame][bin].real(),
                                              1.0e-5);
                    expectWithinAbsoluteError(static_cast<double>(out.imag(0, bin, frame)), expected[frame][bin].imag(),
                                              1.0e-5);
                }

            // The layout is [channels, bins, frames, 2]: frame is the fast axis after re/im.
            expect(out.indexOf(0, 1, 0) == 3 * 2);
            expect(out.indexOf(0, 0, 1) == 2);
        }

        beginTest("A sine centred on a bin lands in that bin with magnitude A * n_fft / 4");
        {
            constexpr int fftSize = 2048, hop = 512, bin = 100;
            constexpr double amplitude = 0.5;
            const auto length = 44100;
            juce::AudioBuffer<float> input(2, length);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < length; ++i)
                    input.setSample(
                        ch, i,
                        static_cast<float>(amplitude *
                                           std::sin(2.0 * juce::MathConstants<double>::pi * bin * i / fftSize + ch)));

            Stft stft(fftSize, hop);
            Spectrogram out;
            stft.process(input, out);

            const auto frame = out.numFrames / 2; // well away from the reflected edges
            for (int ch = 0; ch < 2; ++ch)
            {
                int peak = 0;
                float peakMagnitude = 0.0f;
                for (int b = 0; b < out.numBins; ++b)
                {
                    const auto magnitude = std::hypot(out.real(ch, b, frame), out.imag(ch, b, frame));
                    if (magnitude > peakMagnitude)
                    {
                        peakMagnitude = magnitude;
                        peak = b;
                    }
                }
                expectEquals(peak, bin);
                expectWithinAbsoluteError(static_cast<double>(peakMagnitude), amplitude * fftSize / 4.0, 1.0e-2);

                // Hann leaks only into the two neighbouring bins, at half the peak.
                const auto neighbour = std::hypot(out.real(ch, bin + 1, frame), out.imag(ch, bin + 1, frame));
                expectWithinAbsoluteError(static_cast<double>(neighbour), amplitude * fftSize / 8.0, 1.0e-2);
                const auto far = std::hypot(out.real(ch, bin + 3, frame), out.imag(ch, bin + 3, frame));
                expectLessThan(static_cast<double>(far), 1.0e-2);
            }
        }
    }
};

static StftTests stftTests;

} // namespace gedit::dsp
