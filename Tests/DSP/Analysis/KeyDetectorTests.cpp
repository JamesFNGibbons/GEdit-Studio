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

#include "DSP/Analysis/KeyDetector.h"

#include "DSP/Analysis/FeatureExtractor.h"
#include "SyntheticTracks.h"

#include <juce_core/juce_core.h>

namespace gedit::dsp::analysis
{

class KeyDetectorTests : public juce::UnitTest
{
public:
    KeyDetectorTests() : juce::UnitTest("KeyDetector", "GEdit") {}

    void runTest() override
    {
        // C major, A minor, F# major, Eb minor, G major, D minor, Bb major, E minor.
        const MusicalKey keys[] = {{0, false}, {9, true}, {6, false},  {3, true},
                                   {7, false}, {2, true}, {10, false}, {4, true}};

        for (const auto profile : {KeyProfile::krumhanslKessler, KeyProfile::temperley})
        {
            beginTest(juce::String("Cadences are detected in major and minor keys (") +
                      (profile == KeyProfile::temperley ? "Temperley" : "Krumhansl-Kessler") + ")");
            for (const auto& key : keys)
            {
                const auto features =
                    FeatureExtractor().extract(synthetic::makeCadence(key.tonic, key.isMinor), 44100.0);
                expect(features.has_value());
                const auto estimate = KeyDetector(profile).detect(*features);
                expect(estimate.isValid());
                expect(estimate.key == key, "expected " + key.getName() + ", got " + estimate.key.getName());
                expectGreaterThan(estimate.confidence, 0.1);
            }
        }

        beginTest("A key's own profile is detected with high confidence");
        {
            const std::array<double, 12> cMajorScale = {1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1};
            std::array<double, 12> chroma{};
            for (size_t i = 0; i < 12; ++i)
                chroma[(i + 7) % 12] = cMajorScale[i] + (i == 0 ? 1.0 : 0.0) + (i == 7 ? 0.5 : 0.0); // G major
            const auto estimate = KeyDetector().detect(chroma);
            expect(estimate.key == MusicalKey{7, false});
            expectEquals(estimate.correlations.size(), size_t{24});
        }

        beginTest("Silence and flat spectra have no key");
        {
            expect(!KeyDetector().detect(std::array<double, 12>{}).isValid());
            std::array<double, 12> flat{};
            flat.fill(1.0);
            expect(!KeyDetector().detect(flat).isValid());

            juce::AudioBuffer<float> silence(1, 44100 * 3);
            silence.clear();
            expect(!KeyDetector().detect(*FeatureExtractor().extract(silence, 44100.0)).isValid());
        }
    }
};

static KeyDetectorTests keyDetectorTests;

} // namespace gedit::dsp::analysis
