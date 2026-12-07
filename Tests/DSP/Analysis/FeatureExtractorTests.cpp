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

#include "SyntheticTracks.h"

#include <juce_core/juce_core.h>

namespace gedit::dsp::analysis
{

class FeatureExtractorTests : public juce::UnitTest
{
public:
    FeatureExtractorTests() : juce::UnitTest("FeatureExtractor", "GEdit") {}

    void runTest() override
    {
        beginTest("Decimates to the lowest integer factor at or above the target rate");
        {
            for (const auto [rate, expected] :
                 {std::pair{44100.0, 11025.0}, std::pair{48000.0, 12000.0}, std::pair{96000.0, 12000.0},
                  std::pair{22050.0, 11025.0}, std::pair{8000.0, 8000.0}})
            {
                juce::AudioBuffer<float> audio(1, static_cast<int>(rate * 2.0));
                audio.clear();
                const auto features = FeatureExtractor().extract(audio, rate);
                expect(features.has_value());
                expectEquals(features->analysisSampleRate, expected);
                expectWithinAbsoluteError(features->durationSeconds, 2.0, 1.0e-9);
                expectWithinAbsoluteError(static_cast<double>(features->blockEnergy.size()), 2.0 * features->blockRate,
                                          1.0);
                expectEquals(features->attack.size(), features->blockEnergy.size());
                expectEquals(features->lowBandEnergy.size(), features->blockEnergy.size());
                expectWithinAbsoluteError(static_cast<double>(features->spectralFlux.size()),
                                          2.0 * features->fluxFrameRate, 1.0);
                expect(features->isSilent);
            }
        }

        beginTest("Finds where the sound starts");
        {
            synthetic::DrumTrack spec;
            spec.leadInSeconds = 1.5;
            spec.lengthSeconds = 6.0;
            const auto features = FeatureExtractor().extract(synthetic::makeDrumTrack(spec), 44100.0);
            expect(!features->isSilent);
            expectWithinAbsoluteError(features->audibleStartSeconds, 1.5, 0.005);
        }

        beginTest("An A tone puts its energy in pitch class A");
        {
            std::vector<float> tone(44100 * 3, 0.0f);
            synthetic::addTone(tone, 44100.0, 0.0, 3.0, 57, 0.3f); // A3
            juce::AudioBuffer<float> audio(1, static_cast<int>(tone.size()));
            audio.copyFrom(0, 0, tone.data(), static_cast<int>(tone.size()));

            const auto features = FeatureExtractor().extract(audio, 44100.0);
            const auto& chroma = features->chroma;
            const auto peak = std::distance(chroma.begin(), std::max_element(chroma.begin(), chroma.end()));
            expectEquals(static_cast<int>(peak), 9);
            expectGreaterThan(features->chromaFrames, 0);
        }

        beginTest("Low band follows the bass, not the hats");
        {
            std::vector<float> bass(44100 * 2, 0.0f), hats(44100 * 2, 0.0f);
            juce::Random random(3);
            synthetic::addBass(bass, 44100.0, 0.5, 0.5f);
            synthetic::addHat(hats, 44100.0, 0.5, 0.5f, random);
            const auto lowShare = [](const std::vector<float>& signal)
            {
                juce::AudioBuffer<float> audio(1, static_cast<int>(signal.size()));
                audio.copyFrom(0, 0, signal.data(), static_cast<int>(signal.size()));
                const auto features = FeatureExtractor().extract(audio, 44100.0);
                double low = 0.0, full = 0.0;
                for (size_t j = 0; j < features->blockEnergy.size(); ++j)
                {
                    low += features->lowBandEnergy[j];
                    full += features->blockEnergy[j];
                }
                return low / full;
            };
            expectGreaterThan(lowShare(bass), 0.7);
            expectLessThan(lowShare(hats), 0.05);
        }

        beginTest("Invalid input and cancellation give nothing");
        {
            expect(!FeatureExtractor().extract(juce::AudioBuffer<float>(), 44100.0).has_value());
            juce::AudioBuffer<float> audio(2, 44100);
            audio.clear();
            expect(!FeatureExtractor().extract(audio, 0.0).has_value());

            std::atomic<bool> cancel{true};
            expect(!FeatureExtractor().extract(audio, 44100.0, &cancel).has_value());
        }

        beginTest("Progress reaches the configured scale");
        {
            juce::AudioBuffer<float> audio(1, 44100 * 2);
            audio.clear();
            float progress = 0.0f;
            FeatureExtractor::Options options;
            options.progressScale = 0.5f;
            expect(FeatureExtractor(options)
                       .extract(audio, 44100.0, nullptr, [&progress](float p) { progress = p; })
                       .has_value());
            expectWithinAbsoluteError(progress, 0.5f, 1.0e-6f);
        }
    }
};

static FeatureExtractorTests featureExtractorTests;

} // namespace gedit::dsp::analysis
