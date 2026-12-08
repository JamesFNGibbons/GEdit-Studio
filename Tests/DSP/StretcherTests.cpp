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

#include "DSP/Stretch/Stretcher.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <vector>

namespace gedit::dsp
{

namespace
{
constexpr double testRate = 44100.0;
constexpr int blockSize = 512;

/** Reads a buffer from a position that may start before it (the stretcher's lead-in). */
struct BufferSource final : Stretcher::SampleSource
{
    BufferSource(const juce::AudioBuffer<float>& b, int startPosition) : buffer(b), position(startPosition) {}

    void read(float* const* channels, int numChannels, int numSamples) noexcept override
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto srcCh = juce::jmin(ch, buffer.getNumChannels() - 1);
            for (int i = 0; i < numSamples; ++i)
            {
                const auto p = position + i;
                channels[ch][i] =
                    juce::isPositiveAndBelow(p, buffer.getNumSamples()) ? buffer.getSample(srcCh, p) : 0.0f;
            }
        }
        position += numSamples;
    }

    const juce::AudioBuffer<float>& buffer;
    int position = 0;
};

/** Stretches all of `input` (mono) into `outputLength` samples, block by block. */
juce::AudioBuffer<float> stretch(const juce::AudioBuffer<float>& input, double timeRatio, double pitchScale,
                                 int outputLength, Stretcher::Engine engine = Stretcher::Engine::finer)
{
    Stretcher stretcher;
    stretcher.prepare(blockSize, 1, testRate, engine);
    const auto leadIn = stretcher.reset(timeRatio, pitchScale, false);
    BufferSource source(input, -leadIn);

    juce::AudioBuffer<float> output(1, outputLength);
    for (int done = 0; done < outputLength; done += blockSize)
    {
        const auto n = juce::jmin(blockSize, outputLength - done);
        float* channels[] = {output.getWritePointer(0, done)};
        stretcher.process(channels, n, source);
    }
    return output;
}

juce::AudioBuffer<float> makeSine(double frequency, int length)
{
    juce::AudioBuffer<float> buffer(1, length);
    for (int i = 0; i < length; ++i)
        buffer.setSample(
            0, i, static_cast<float>(0.5 * std::sin(juce::MathConstants<double>::twoPi * frequency * i / testRate)));
    return buffer;
}

/** The frequency of the strongest FFT bin of x[from, from + 2^15), Hann-windowed. */
double peakFrequency(const juce::AudioBuffer<float>& x, int from)
{
    constexpr int order = 15;
    constexpr int size = 1 << order;
    juce::dsp::FFT fft(order);
    std::vector<float> data(static_cast<size_t>(2 * size), 0.0f);
    for (int i = 0; i < size; ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / size);
        data[static_cast<size_t>(i)] = static_cast<float>(w * x.getSample(0, from + i));
    }
    fft.performFrequencyOnlyForwardTransform(data.data());
    int best = 1;
    for (int k = 1; k < size / 2; ++k)
        if (data[static_cast<size_t>(k)] > data[static_cast<size_t>(best)])
            best = k;
    return best * testRate / size;
}
} // namespace

class StretcherTests : public juce::UnitTest
{
public:
    StretcherTests() : juce::UnitTest("Stretcher", "GEdit") {}

    void runTest() override
    {
        beginTest("Ratio 1 and pitch 0 pass the audio through, sample-aligned");
        {
            const int length = static_cast<int>(3.0 * testRate);
            const auto input = makeSine(440.0, length);
            const auto output = stretch(input, 1.0, 1.0, length);

            // Away from the start (where the stretcher settles), the output is the input, in time.
            double error = 0.0, signal = 0.0;
            for (int i = static_cast<int>(0.5 * testRate); i < length - blockSize; ++i)
            {
                const auto d = static_cast<double>(output.getSample(0, i) - input.getSample(0, i));
                error += d * d;
                signal += static_cast<double>(input.getSample(0, i)) * input.getSample(0, i);
            }
            expectLessThan(std::sqrt(error / signal), 0.05);
        }

        beginTest("Pitch +12 semitones doubles a sine's frequency and keeps its length");
        {
            const int length = static_cast<int>(3.0 * testRate);
            const auto input = makeSine(440.0, length);
            const auto output = stretch(input, 1.0, Stretcher::pitchScaleFor(12.0), length);
            const auto binHz = testRate / (1 << 15);
            expectWithinAbsoluteError(peakFrequency(output, static_cast<int>(0.5 * testRate)), 880.0, 2.0 * binHz);
            expectWithinAbsoluteError(Stretcher::pitchScaleFor(12.0), 2.0, 1.0e-12);
            expectWithinAbsoluteError(Stretcher::pitchScaleFor(-1.0, 100.0), 1.0, 1.0e-12);
        }

        beginTest("A click train at 120 BPM stretched to 128 BPM keeps its clicks within 1 ms of the grid");
        {
            for (const auto engine : {Stretcher::Engine::finer, Stretcher::Engine::faster})
            {
                const auto sourceBeat = 60.0 / 120.0 * testRate;
                const auto offset = 0.05 * testRate;
                const int beats = 16;
                const int length = static_cast<int>(offset + (beats + 1) * sourceBeat);

                // A click: 2 ms of a decaying 2 kHz tone.
                juce::AudioBuffer<float> input(1, length);
                input.clear();
                for (int k = 0; k < beats; ++k)
                {
                    const auto at = static_cast<int>(offset + k * sourceBeat);
                    for (int i = 0; i < static_cast<int>(0.002 * testRate); ++i)
                        input.setSample(
                            0, at + i,
                            static_cast<float>(0.8 * std::exp(-i / 30.0) *
                                               std::sin(juce::MathConstants<double>::twoPi * 2000.0 * i / testRate)));
                }

                const auto timeRatio = 120.0 / 128.0;
                const int outLength = static_cast<int>(length * timeRatio);
                const auto output = stretch(input, timeRatio, 1.0, outLength, engine);

                const auto tolerance = 0.001 * testRate;
                const auto window = static_cast<int>(0.02 * testRate);
                for (int k = 1; k < beats - 1; ++k)
                {
                    const auto expected = (offset + k * sourceBeat) * timeRatio;
                    const auto from = juce::jmax(0, static_cast<int>(expected) - window);
                    const auto to = juce::jmin(outLength, static_cast<int>(expected) + window);
                    float peak = 0.0f;
                    for (int i = from; i < to; ++i)
                        peak = juce::jmax(peak, std::abs(output.getSample(0, i)));
                    int onset = to;
                    for (int i = from; i < to; ++i)
                        if (std::abs(output.getSample(0, i)) > 0.3f * peak)
                        {
                            onset = i;
                            break;
                        }
                    expect(peak > 0.1f, "click " + juce::String(k) + " is missing");
                    expectLessOrEqual(std::abs(onset - expected), tolerance,
                                      "click " + juce::String(k) + " is off the grid");
                }
            }
        }

        beginTest("An unprepared stretcher writes silence; reset reports its lead-in and latency");
        {
            Stretcher unprepared;
            juce::AudioBuffer<float> input(1, 16);
            input.clear();
            BufferSource source(input, 0);
            std::vector<float> out(64, 1.0f);
            float* channels[] = {out.data()};
            unprepared.process(channels, 64, source);
            for (const auto v : out)
                expect(juce::exactlyEqual(v, 0.0f));

            Stretcher s;
            s.prepare(blockSize, 2, testRate);
            expect(s.isPrepared());
            const auto leadIn = s.reset(0.9, 1.0, true);
            expectEquals(leadIn, s.getLeadIn());
            expectGreaterOrEqual(s.getStartDelay(), 0);
            expect(s.getPreserveFormants());
        }
    }
};

static StretcherTests stretcherTests;

} // namespace gedit::dsp
