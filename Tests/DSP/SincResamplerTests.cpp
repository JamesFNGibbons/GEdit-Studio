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

#include "DSP/Resampling/SincResampler.h"

#include <cmath>
#include <utility>
#include <vector>

namespace gedit::dsp
{

class SincResamplerTests : public juce::UnitTest
{
public:
    SincResamplerTests() : juce::UnitTest("SincResampler", "GEdit") {}

    static constexpr double amplitude = 0.5;

    static juce::AudioBuffer<float> makeSine(double frequency, double rate, int length)
    {
        juce::AudioBuffer<float> buffer(1, length);
        for (int i = 0; i < length; ++i)
            buffer.setSample(
                0, i,
                static_cast<float>(amplitude * std::sin(2.0 * juce::MathConstants<double>::pi * frequency * i / rate)));
        return buffer;
    }

    /** The steady part of a resampled buffer: away from the edges, where the input's abrupt start
        and end spread energy across the spectrum. */
    static std::pair<int, int> steadyRange(const SincResampler& resampler, double from, double to, int length)
    {
        const auto margin = static_cast<int>(std::ceil(resampler.getHalfLength() * to / from)) + 16;
        return {margin, length - margin};
    }

    /** Largest difference (in dB relative to the sine's amplitude) between `output` and the ideal
        sine at the output rate, at the same phase: checks passband flatness and timing together. */
    static double errorAgainstIdealDb(const juce::AudioBuffer<float>& output, double frequency, double rate,
                                      std::pair<int, int> range)
    {
        double worst = 0.0;
        for (int i = range.first; i < range.second; ++i)
        {
            const auto ideal = amplitude * std::sin(2.0 * juce::MathConstants<double>::pi * frequency * i / rate);
            worst = std::max(worst, std::abs(static_cast<double>(output.getSample(0, i)) - ideal));
        }
        return juce::Decibels::gainToDecibels(worst / amplitude, -400.0);
    }

    /** RMS of `output` over `range`, in dB relative to the input sine's RMS. */
    static double levelDb(const juce::AudioBuffer<float>& output, std::pair<int, int> range)
    {
        double sum = 0.0;
        for (int i = range.first; i < range.second; ++i)
            sum += static_cast<double>(output.getSample(0, i)) * output.getSample(0, i);
        const auto rms = std::sqrt(sum / (range.second - range.first));
        return juce::Decibels::gainToDecibels(rms / (amplitude / std::sqrt(2.0)), -400.0);
    }

    /** RMS of what is left after removing the best-fitting sine at `frequency` (least squares),
        in dB relative to the input sine's RMS: images, aliases and noise. */
    static double residualDb(const juce::AudioBuffer<float>& output, double frequency, double rate,
                             std::pair<int, int> range)
    {
        double ss = 0.0, cc = 0.0, sc = 0.0, sy = 0.0, cy = 0.0;
        for (int i = range.first; i < range.second; ++i)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi * frequency * i / rate;
            const auto s = std::sin(phase), c = std::cos(phase), y = static_cast<double>(output.getSample(0, i));
            ss += s * s;
            cc += c * c;
            sc += s * c;
            sy += s * y;
            cy += c * y;
        }
        const auto det = ss * cc - sc * sc;
        const auto a = (sy * cc - cy * sc) / det, b = (cy * ss - sy * sc) / det;

        double sum = 0.0;
        for (int i = range.first; i < range.second; ++i)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi * frequency * i / rate;
            const auto r = static_cast<double>(output.getSample(0, i)) - a * std::sin(phase) - b * std::cos(phase);
            sum += r * r;
        }
        const auto rms = std::sqrt(sum / (range.second - range.first));
        return juce::Decibels::gainToDecibels(rms / (amplitude / std::sqrt(2.0)), -400.0);
    }

    void runTest() override
    {
        beginTest("Output length and exact phases for common rate pairs");
        {
            const SincResampler down(48000.0, 44100.0);
            expect(down.usesExactPhases());
            expect(down.getOutputLength(48000) == 44100);
            expect(down.getOutputLength(1) == 1);
            expect(SincResampler(96000.0, 44100.0).usesExactPhases());
            expect(SincResampler(44100.0, 48000.0).getOutputLength(44100) == 48000);
            expect(!SincResampler(44100.5, 48000.0).usesExactPhases());
            expect(!SincResampler(0.0, 48000.0).getOutputLength(100).has_value());
        }

        const std::pair<double, double> pairs[] = {
            {48000.0, 44100.0}, {96000.0, 44100.0}, {88200.0, 44100.0}, {44100.0, 48000.0}, {47999.5, 44100.0}};

        beginTest("Passband: a stepped sine sweep to 19.5 kHz comes out flat and on time");
        {
            double worstDb = -400.0;
            for (const auto& [from, to] : pairs)
            {
                const SincResampler resampler(from, to);
                for (double frequency = 20.0; frequency < 19600.0; frequency *= 1.5)
                {
                    const auto f = std::min(frequency, 19500.0);
                    const auto input = makeSine(f, from, static_cast<int>(from / 8));
                    juce::AudioBuffer<float> output;
                    expect(resampler.process(input, output));
                    const auto range = steadyRange(resampler, from, to, output.getNumSamples());
                    const auto error = errorAgainstIdealDb(output, f, to, range);
                    worstDb = std::max(worstDb, error);
                    // -100 dB of error bounds the ripple to about 0.0001 dB.
                    expectLessThan(error, -100.0,
                                   juce::String(from) + " -> " + juce::String(to) + " at " + juce::String(f) + " Hz");
                }
            }
            logMessage("Worst passband deviation from the ideal sine: " + juce::String(worstDb, 1) + " dB");
        }

        beginTest("Stopband: sines above the output's Nyquist are attenuated by more than 100 dB");
        {
            double worstDb = -400.0;
            for (const auto& [from, to] : pairs)
            {
                if (to >= from)
                    continue;
                const SincResampler resampler(from, to);
                // Sweep from just above the output's Nyquist to just below the input's.
                for (double f = to / 2.0 + 30.0; f < from / 2.0 - 30.0; f += (from / 2.0 - to / 2.0) / 23.0)
                {
                    const auto input = makeSine(f, from, static_cast<int>(from / 8));
                    juce::AudioBuffer<float> output;
                    expect(resampler.process(input, output));
                    const auto level = levelDb(output, steadyRange(resampler, from, to, output.getNumSamples()));
                    worstDb = std::max(worstDb, level);
                    expectLessThan(level, -100.0,
                                   juce::String(from) + " -> " + juce::String(to) + " at " + juce::String(f) + " Hz");
                }
            }
            logMessage("Worst stopband level (aliasing) when downsampling: " + juce::String(worstDb, 1) + " dB");
        }

        beginTest("Upsampling leaves no images: residual after the fitted sine is below -100 dB");
        {
            double worstDb = -400.0;
            const SincResampler resampler(44100.0, 48000.0);
            for (const auto f : {100.0, 1000.0, 5000.0, 12000.0, 19000.0, 21000.0})
            {
                const auto input = makeSine(f, 44100.0, 44100 / 8);
                juce::AudioBuffer<float> output;
                expect(resampler.process(input, output));
                const auto residual =
                    residualDb(output, f, 48000.0, steadyRange(resampler, 44100.0, 48000.0, output.getNumSamples()));
                worstDb = std::max(worstDb, residual);
                expectLessThan(residual, -100.0, juce::String(f) + " Hz");
            }
            logMessage("Worst image/noise residual when upsampling: " + juce::String(worstDb, 1) + " dB");
        }

        beginTest("Channels are resampled independently and a set cancel flag stops it");
        {
            juce::AudioBuffer<float> input(2, 4800);
            input.clear();
            input.setSample(1, 2400, 1.0f);
            juce::AudioBuffer<float> output;
            expect(SincResampler::resample(input, 48000.0, 44100.0, output));
            expectEquals(output.getNumChannels(), 2);
            expectEquals(output.getNumSamples(), 4410);
            expectEquals(output.getMagnitude(0, 0, output.getNumSamples()), 0.0f);
            // The impulse at 50 ms comes out centred at 50 ms.
            int peak = 0;
            for (int i = 0; i < output.getNumSamples(); ++i)
                if (std::abs(output.getSample(1, i)) > std::abs(output.getSample(1, peak)))
                    peak = i;
            expectEquals(peak, 2205);

            const std::atomic<bool> cancel{true};
            expect(!SincResampler::resample(input, 48000.0, 44100.0, output, &cancel));
        }

        beginTest("Streaming in blocks of any size matches process() exactly");
        {
            juce::Random random(7);
            const int length = 20011;
            juce::AudioBuffer<float> input(2, length);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < length; ++i)
                    input.setSample(c, i, random.nextFloat() * 2.0f - 1.0f);

            // Exact phases both ways, and an irrational-looking ratio that interpolates the table.
            for (const auto& [from, to] :
                 {std::pair{48000.0, 44100.0}, std::pair{44100.0, 48000.0}, std::pair{44100.0, 44100.0 * 1.0001234}})
            {
                const SincResampler resampler(from, to);
                juce::AudioBuffer<float> whole;
                expect(resampler.process(input, whole));

                SincResampler::Stream stream(resampler, 2, length);
                expect(stream.isValid());
                expectEquals(stream.getOutputLength(), whole.getNumSamples());

                juce::AudioBuffer<float> streamed(2, whole.getNumSamples()), block;
                int written = 0;
                const auto append = [&](int count)
                {
                    for (int c = 0; c < 2; ++c)
                        if (count > 0 && written + count <= streamed.getNumSamples())
                            streamed.copyFrom(c, written, block, c, 0, count);
                    written += count;
                };
                for (int pos = 0; pos < length;)
                {
                    const auto count = juce::jmin(length - pos, 1 + random.nextInt(3000));
                    append(stream.push(input, pos, count, block));
                    pos += count;
                }
                append(stream.finish(block));
                expectEquals(written, whole.getNumSamples());
                expectEquals(stream.getNumOutputsWritten(), whole.getNumSamples());

                int mismatches = 0;
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < juce::jmin(written, whole.getNumSamples()); ++i)
                        if (!juce::exactlyEqual(streamed.getSample(c, i), whole.getSample(c, i)))
                            ++mismatches;
                expectEquals(mismatches, 0, juce::String(from) + " -> " + juce::String(to));
            }
        }
    }
};

static SincResamplerTests sincResamplerTests;

} // namespace gedit::dsp
