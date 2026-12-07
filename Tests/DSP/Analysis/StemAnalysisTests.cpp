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

#include "DSP/Analysis/StemAnalysis.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <vector>

namespace gedit::dsp::analysis
{

namespace
{

constexpr double rate = 44100.0;

juce::AudioBuffer<float> makeSilence(int numChannels, double seconds)
{
    juce::AudioBuffer<float> buffer(numChannels, juce::roundToInt(seconds * rate));
    buffer.clear();
    return buffer;
}

void addSine(juce::AudioBuffer<float>& buffer, double frequency, float amplitude, double fromSeconds, double toSeconds)
{
    const int numSamples = buffer.getNumSamples();
    const int first = juce::jlimit(0, numSamples, juce::roundToInt(fromSeconds * rate));
    const int last = juce::jlimit(0, numSamples, juce::roundToInt(toSeconds * rate));

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int i = first; i < last; ++i)
        {
            const double phase = juce::MathConstants<double>::twoPi * frequency * static_cast<double>(i) / rate;
            buffer.addSample(channel, i, amplitude * static_cast<float>(std::sin(phase)));
        }
}

void addNoise(juce::AudioBuffer<float>& buffer, float amplitude, juce::int64 seed)
{
    juce::Random random(seed);
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.addSample(channel, i, amplitude * (2.0f * random.nextFloat() - 1.0f));
}

juce::AudioBuffer<float> sumOf(const std::vector<const juce::AudioBuffer<float>*>& parts)
{
    juce::AudioBuffer<float> sum(parts.front()->getNumChannels(), parts.front()->getNumSamples());
    sum.clear();
    for (const auto* part : parts)
        for (int channel = 0; channel < sum.getNumChannels(); ++channel)
            sum.addFrom(channel, 0, *part, channel, 0, sum.getNumSamples());
    return sum;
}

juce::AudioBuffer<float> makeConstant(int numChannels, int numSamples, float value)
{
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    for (int channel = 0; channel < numChannels; ++channel)
        juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), value, numSamples);
    return buffer;
}

} // namespace

class StemAnalysisTests : public juce::UnitTest
{
public:
    StemAnalysisTests() : juce::UnitTest("StemAnalysis", "GEdit") {}

    void runTest() override
    {
        beginTest("Sine bursts become vocal sections; short gaps merge and blips are dropped");
        {
            auto vocal = makeSilence(1, 17.0);
            addSine(vocal, 300.0, 0.5f, 1.0, 3.0);
            addSine(vocal, 300.0, 0.5f, 5.0, 8.0);
            addSine(vocal, 300.0, 0.5f, 10.0, 11.5); // 0.3 s gap: merged with the next
            addSine(vocal, 300.0, 0.5f, 11.8, 13.0);
            addSine(vocal, 300.0, 0.5f, 15.0, 15.4); // shorter than 1 s: dropped
            addNoise(vocal, 0.002f, 42);             // quiet noise floor (bleed) is never vocal

            const auto sections = findVocalSections(vocal, rate);
            expectEquals(static_cast<int>(sections.size()), 3);

            if (sections.size() == 3)
            {
                const double expected[3][2] = {{1.0, 3.0}, {5.0, 8.0}, {10.0, 13.0}};
                for (size_t i = 0; i < 3; ++i)
                {
                    expectWithinAbsoluteError(sections[i].startSeconds, expected[i][0], 0.1);
                    expectWithinAbsoluteError(sections[i].endSeconds, expected[i][1], 0.1);
                }
            }
        }

        beginTest("Silence and noise have no vocal sections");
        {
            expect(findVocalSections(makeSilence(2, 5.0), rate).empty());

            auto noise = makeSilence(1, 5.0);
            addNoise(noise, 0.5f, 7);
            expect(findVocalSections(noise, rate).empty());
        }

        beginTest("Identical stems score high bleed and null perfectly");
        {
            auto a = makeSilence(1, 5.0);
            addSine(a, 440.0, 0.5f, 0.0, 5.0);
            const auto mix = sumOf({&a, &a});

            StemSetQualityReport report;
            const auto result =
                analyseStemQuality(mix, {{"A", StemRole::other, &a}, {"B", StemRole::other, &a}}, rate, report);
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(static_cast<int>(report.stems.size()), 2);
            expectGreaterThan(report.pairwiseBleed[0][1], 0.99);
            expectGreaterThan(report.stems[0].bleedScore, 0.9);
            expectGreaterThan(report.overallBleedScore, 0.9);
            expectLessThan(report.stems[0].confidence, 0.1);
            expectLessOrEqual(report.nullResidualDb, -100.0);
            expectEquals(static_cast<int>(report.confidenceStrip.size()), 5);
        }

        beginTest("Stems with different tones score low bleed");
        {
            auto a = makeSilence(1, 5.0);
            addSine(a, 440.0, 0.5f, 0.0, 5.0);
            auto b = makeSilence(1, 5.0);
            addSine(b, 3520.0, 0.5f, 0.0, 5.0);
            const auto mix = sumOf({&a, &b});

            StemSetQualityReport report;
            const auto result =
                analyseStemQuality(mix, {{"A", StemRole::other, &a}, {"B", StemRole::other, &b}}, rate, report);
            expect(result.wasOk(), result.getErrorMessage());
            expectLessThan(report.pairwiseBleed[0][1], 0.05);
            expectLessThan(report.stems[1].bleedScore, 0.05);
            expectGreaterThan(report.overallConfidence, 0.9);
            expectWithinAbsoluteError(report.stems[0].energyRelativeToMixDb, -3.01, 0.05);
            expectWithinAbsoluteError(report.stems[1].energyRelativeToMixDb, -3.01, 0.05);

            for (const auto value : report.stems[0].confidenceStrip)
                expectGreaterThan(value, 0.9f);
        }

        beginTest("Null residual of a mix the stems do not fully explain");
        {
            auto a = makeSilence(2, 4.0);
            addSine(a, 440.0, 0.5f, 0.0, 4.0);
            auto b = makeSilence(2, 4.0);
            addSine(b, 3520.0, 0.5f, 0.0, 4.0);
            auto missing = makeSilence(2, 4.0);
            addSine(missing, 1000.0, 0.05f, 0.0, 4.0);
            const auto mix = sumOf({&a, &b, &missing});

            StemSetQualityReport report;
            const auto result =
                analyseStemQuality(mix, {{"A", StemRole::other, &a}, {"B", StemRole::other, &b}}, rate, report);
            expect(result.wasOk(), result.getErrorMessage());

            // 0.05^2 / 2 against 2 * 0.5^2 / 2 + 0.05^2 / 2: 0.00125 / 0.25125.
            expectWithinAbsoluteError(report.nullResidualDb, 10.0 * std::log10(0.00125 / 0.25125), 0.2);
            expectWithinAbsoluteError(report.nullResidualRmsDb, 10.0 * std::log10(0.00125), 0.2);
        }

        beginTest("Stem quality fails cleanly without stems");
        {
            const auto mix = makeSilence(1, 1.0);
            StemSetQualityReport report;
            expect(analyseStemQuality(mix, {}, rate, report).failed());
            expect(analyseStemQuality(mix, {{"Empty", StemRole::other, nullptr}}, rate, report).failed());
        }

        beginTest("Peak, RMS and loudness of a sine");
        {
            auto sine = makeSilence(2, 2.0);
            addSine(sine, 441.0, 0.5f, 0.0, 2.0);

            const auto levels = measureLevels(sine, rate);
            expectWithinAbsoluteError(levels.peakDb, 20.0 * std::log10(0.5), 0.01);
            expectWithinAbsoluteError(levels.rmsDb, 20.0 * std::log10(0.5 / std::sqrt(2.0)), 0.01);
            expectWithinAbsoluteError(levels.loudnessDb, levels.rmsDb, 0.05);
        }

        beginTest("Sample peak of a single spike, and silence");
        {
            auto spike = makeSilence(2, 1.0);
            spike.setSample(1, 1000, -0.9f);

            const auto levels = measureLevels(spike, rate);
            expectWithinAbsoluteError(levels.peakDb, 20.0 * std::log10(0.9), 0.01);
            expectLessThan(levels.rmsDb, -40.0);

            const auto silent = measureLevels(makeSilence(1, 1.0), rate);
            expectEquals(silent.peakDb, StemLevels::silenceDb);
            expectEquals(silent.rmsDb, StemLevels::silenceDb);
            expectEquals(silent.loudnessDb, StemLevels::silenceDb);
        }

        beginTest("Rhythm and harmonic mixes from four stems");
        {
            const auto drums = makeConstant(2, 100, 0.1f);
            const auto bass = makeConstant(1, 100, 0.2f);
            const auto vocals = makeConstant(2, 100, 0.4f);
            const auto other = makeConstant(2, 80, 0.05f);

            const auto mixes = buildStemAnalysisMixes({{"Drums", StemRole::drums, &drums},
                                                       {"Bass", StemRole::bass, &bass},
                                                       {"Vocals", StemRole::vocals, &vocals},
                                                       {"Other", StemRole::other, &other}});

            expectEquals(mixes.rhythm.getNumChannels(), 2);
            expectEquals(mixes.rhythm.getNumSamples(), 100);
            expectWithinAbsoluteError(mixes.rhythm.getSample(1, 10), 0.3f, 1.0e-6f);
            expectWithinAbsoluteError(mixes.harmonic.getSample(0, 10), 0.65f, 1.0e-6f);
            expectWithinAbsoluteError(mixes.harmonic.getSample(1, 90), 0.6f, 1.0e-6f);
        }

        beginTest("Rhythm and harmonic mixes from vocals and instrumental");
        {
            const auto vocals = makeConstant(2, 50, 0.4f);
            const auto instrumental = makeConstant(2, 50, 0.2f);

            const auto mixes = buildStemAnalysisMixes(
                {{"Vocals", StemRole::vocals, &vocals}, {"Instrumental", StemRole::instrumental, &instrumental}});

            expectWithinAbsoluteError(mixes.rhythm.getSample(0, 0), 0.2f, 1.0e-6f);
            expectWithinAbsoluteError(mixes.harmonic.getSample(0, 0), 0.6f, 1.0e-6f);
        }

        beginTest("Stem roles from names");
        {
            expect(stemRoleFromName("Vocals") == StemRole::vocals);
            expect(stemRoleFromName("Instrumental") == StemRole::instrumental);
            expect(stemRoleFromName("Drums") == StemRole::drums);
            expect(stemRoleFromName("Bass") == StemRole::bass);
            expect(stemRoleFromName("Other") == StemRole::other);
        }
    }
};

static StemAnalysisTests stemAnalysisTests;

} // namespace gedit::dsp::analysis
