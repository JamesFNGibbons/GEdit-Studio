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

#include "DSP/Analysis/BandWaveform.h"

#include <cmath>
#include <vector>

namespace gedit::dsp::analysis
{

class BandWaveformTests : public juce::UnitTest
{
public:
    BandWaveformTests() : juce::UnitTest("BandWaveform", "GEdit") {}

    void runTest() override
    {
        constexpr double rate = 44100.0;

        beginTest("Bins are a whole number of samples and cover all the audio");
        {
            BandWaveformAnalyser analyser;
            analyser.prepare(rate, 0.0025);
            expectEquals(analyser.getSamplesPerBin(), 110);

            std::vector<float> silence(1000, 0.0f);
            analyser.process(silence.data(), silence.data(), static_cast<int>(silence.size()));
            const auto wave = analyser.finish();
            expectEquals(static_cast<int>(wave.bins.size()), 10); // 9 full bins + a partial one
            expectWithinAbsoluteError(wave.binSeconds, 110.0 / rate, 1.0e-12);
            expectEquals(wave.getPeak(), 0.0f);
        }

        beginTest("A click's peak lands in exactly the bin that contains it, on either channel");
        {
            BandWaveformAnalyser analyser;
            analyser.prepare(rate, 100.0 / rate);
            std::vector<float> left(1000, 0.0f), right(1000, 0.0f);
            left[350] = 0.8f;
            right[799] = -0.6f;
            analyser.process(left.data(), right.data(), 1000);
            const auto wave = analyser.finish();

            expectEquals(static_cast<int>(wave.bins.size()), 10);
            for (size_t i = 0; i < wave.bins.size(); ++i)
            {
                const auto expected = i == 3 ? 0.8f : (i == 7 ? 0.6f : 0.0f);
                expectEquals(wave.bins[i].peak, expected, "bin " + juce::String(static_cast<int>(i)));
            }
            expectEquals(wave.getPeak(), 0.8f);
        }

        beginTest("Feeding audio in pieces gives the same result as all at once");
        {
            const auto signal = sine(rate, 440.0, 5000, 0.5f);
            BandWaveformAnalyser whole, pieces;
            whole.prepare(rate, 0.003);
            pieces.prepare(rate, 0.003);
            whole.process(signal.data(), nullptr, static_cast<int>(signal.size()));
            for (int start = 0; start < static_cast<int>(signal.size()); start += 77)
                pieces.process(signal.data() + start, nullptr, juce::jmin(77, static_cast<int>(signal.size()) - start));

            const auto a = whole.finish(), b = pieces.finish();
            expectEquals(static_cast<int>(a.bins.size()), static_cast<int>(b.bins.size()));
            bool same = a.bins.size() == b.bins.size();
            for (size_t i = 0; same && i < a.bins.size(); ++i)
                same = juce::exactlyEqual(a.bins[i].peak, b.bins[i].peak) &&
                       juce::approximatelyEqual(a.bins[i].low, b.bins[i].low) &&
                       juce::approximatelyEqual(a.bins[i].mid, b.bins[i].mid) &&
                       juce::approximatelyEqual(a.bins[i].high, b.bins[i].high);
            expect(same);
        }

        beginTest("Summarise merges bins: the largest peak and the mean energy");
        {
            BandWaveform wave;
            wave.binSeconds = 0.5;
            wave.bins = {{0.1f, 1.0f, 0.0f, 0.0f}, {0.9f, 3.0f, 2.0f, 0.0f}, {0.2f, 2.0f, 4.0f, 6.0f}};
            expectWithinAbsoluteError(wave.getLengthSeconds(), 1.5, 1.0e-12);

            const auto all = wave.summarise(0.0, 1.5);
            expectEquals(all.peak, 0.9f);
            expectWithinAbsoluteError(all.low, 2.0f, 1.0e-6f);
            expectWithinAbsoluteError(all.mid, 2.0f, 1.0e-6f);
            expectWithinAbsoluteError(all.high, 2.0f, 1.0e-6f);

            // Partly covered bins count; a range inside one bin returns that bin.
            const auto lastTwo = wave.summarise(0.7, 1.2);
            expectEquals(lastTwo.peak, 0.9f);
            expectWithinAbsoluteError(lastTwo.mid, 3.0f, 1.0e-6f);
            const auto inside = wave.summarise(1.1, 1.1);
            expectEquals(inside.peak, 0.2f);

            // Outside the waveform: silence.
            expectEquals(wave.summarise(2.0, 3.0).peak, 0.0f);
            expectEquals(wave.summarise(-2.0, -1.0).peak, 0.0f);
            expectEquals(BandWaveform{}.summarise(0.0, 1.0).peak, 0.0f);
        }

        beginTest("Colour mix: the dominant band is 1; equal bands make white; silence is black");
        {
            const BandWaveform::ColourMapping flat;
            const auto red = BandWaveform::colourMix({1.0f, 0.25f, 0.0f, 0.0f}, flat);
            expectEquals(red[0], 1.0f);
            expectEquals(red[1], 0.0f);
            expectEquals(red[2], 0.0f);

            const auto white = BandWaveform::colourMix({1.0f, 0.04f, 0.04f, 0.04f}, flat);
            for (auto c : white)
                expectWithinAbsoluteError(c, 1.0f, 1.0e-6f);

            const auto black = BandWaveform::colourMix({}, flat);
            for (auto c : black)
                expectEquals(c, 0.0f);

            // RMS, not energy: a band with a quarter of the energy is at half the level.
            const auto half = BandWaveform::colourMix({1.0f, 1.0f, 0.25f, 0.0f}, flat);
            expectWithinAbsoluteError(half[1], 0.5f, 1.0e-6f);

            // Weights rebalance the bands; contrast pushes the weaker ones down.
            BandWaveform::ColourMapping weighted;
            weighted.highWeight = 4.0f;
            const auto boosted = BandWaveform::colourMix({1.0f, 1.0f, 0.0f, 0.0625f}, weighted); // high RMS 0.25
            expectWithinAbsoluteError(boosted[0], 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(boosted[2], 1.0f, 1.0e-6f);

            BandWaveform::ColourMapping contrasty;
            contrasty.contrast = 2.0f;
            const auto sharp = BandWaveform::colourMix({1.0f, 1.0f, 0.25f, 0.0f}, contrasty);
            expectWithinAbsoluteError(sharp[1], 0.25f, 1.0e-6f);
        }

        beginTest("A bass tone reads red, a mid tone green and a hi-hat-like tone blue");
        {
            const BandWaveform::ColourMapping flat;
            const std::pair<double, int> cases[] = {{60.0, 0}, {1000.0, 1}, {9000.0, 2}};
            for (const auto& [frequency, band] : cases)
            {
                const auto signal = sine(rate, frequency, static_cast<int>(rate), 0.7f);
                BandWaveformAnalyser analyser;
                analyser.prepare(rate, 0.01);
                analyser.process(signal.data(), signal.data(), static_cast<int>(signal.size()));
                const auto wave = analyser.finish();
                const auto mix = BandWaveform::colourMix(wave.summarise(0.5, 1.0), flat);
                for (size_t c = 0; c < 3; ++c)
                {
                    if (static_cast<int>(c) == band)
                        expectEquals(mix[c], 1.0f);
                    else
                        expectLessThan(mix[c], 0.2f);
                }
                expectWithinAbsoluteError(wave.getPeak(), 0.7f, 0.01f);
                // A sine's RMS is its peak / sqrt(2), whichever band it falls in.
                expectWithinAbsoluteError(wave.summarise(0.5, 1.0).getRms(), 0.7f / std::sqrt(2.0f), 0.05f);
            }
        }

        beginTest("Each band's energy is shifted back by its filter delay, so it lines up with the sound");
        {
            // A Hann-windowed burst in each band, analysed with one-sample bins: the centre of the band's
            // energy must sit at the centre of the burst (uncorrected, the low band's is ~2.4 ms late).
            const std::pair<double, int> cases[] = {{60.0, 0}, {700.0, 1}, {6000.0, 2}};
            for (const auto& [frequency, band] : cases)
            {
                const auto start = 4410, length = static_cast<int>(0.06 * rate);
                std::vector<float> signal(static_cast<size_t>(start + length + 8820), 0.0f);
                for (int i = 0; i < length; ++i)
                {
                    const auto window = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / length);
                    signal[static_cast<size_t>(start + i)] = static_cast<float>(
                        0.8 * window * std::sin(juce::MathConstants<double>::twoPi * frequency * i / rate));
                }

                BandWaveformAnalyser analyser;
                analyser.prepare(rate, 1.0 / rate);
                analyser.process(signal.data(), nullptr, static_cast<int>(signal.size()));
                const auto wave = analyser.finish();
                expectEquals(static_cast<int>(wave.bins.size()), static_cast<int>(signal.size()));

                double sum = 0.0, moment = 0.0;
                for (size_t i = 0; i < wave.bins.size(); ++i)
                {
                    const auto& bin = wave.bins[i];
                    const auto energy = static_cast<double>(band == 0 ? bin.low : band == 1 ? bin.mid : bin.high);
                    sum += energy;
                    moment += energy * static_cast<double>(i);
                }
                const auto centreMs = (moment / sum - (start + length / 2.0)) / rate * 1000.0;
                expectWithinAbsoluteError(centreMs, 0.0, 0.1, "band " + juce::String(band));
            }
        }

        beginTest("The peak is not delayed, and bins still cover exactly the input");
        {
            BandWaveformAnalyser analyser;
            analyser.prepare(rate, 1.0 / rate);
            expectGreaterThan(analyser.getAlignmentDelay(), 0);
            std::vector<float> click(500, 0.0f);
            click[7] = 0.5f;
            analyser.process(click.data(), nullptr, 3);
            analyser.process(click.data() + 3, nullptr, 497);
            const auto wave = analyser.finish();
            expectEquals(static_cast<int>(wave.bins.size()), 500);
            for (size_t i = 0; i < wave.bins.size(); ++i)
                expectEquals(wave.bins[i].peak, i == 7 ? 0.5f : 0.0f);

            // Less input than the delay still gives one bin per sample.
            analyser.prepare(rate, 1.0 / rate);
            analyser.process(click.data(), nullptr, 2);
            expectEquals(static_cast<int>(analyser.finish().bins.size()), 2);
            analyser.prepare(rate, 1.0 / rate);
            expect(analyser.finish().bins.empty());
        }
    }

private:
    static std::vector<float> sine(double rate, double frequency, int numSamples, float level)
    {
        std::vector<float> out(static_cast<size_t>(numSamples));
        for (int i = 0; i < numSamples; ++i)
            out[static_cast<size_t>(i)] =
                level * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency * i / rate));
        return out;
    }
};

static BandWaveformTests bandWaveformTests;

} // namespace gedit::dsp::analysis
