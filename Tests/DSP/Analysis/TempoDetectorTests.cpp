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

#include "DSP/Analysis/TempoDetector.h"

#include "DSP/Analysis/FeatureExtractor.h"
#include "SyntheticTracks.h"

#include <juce_core/juce_core.h>

namespace gedit::dsp::analysis
{

class TempoDetectorTests : public juce::UnitTest
{
public:
    TempoDetectorTests() : juce::UnitTest("TempoDetector", "GEdit") {}

    void runTest() override
    {
        beginTest("Detects the tempo of drum loops to within 0.1 BPM");
        {
            for (const auto bpm : {92.0, 100.0, 124.0, 128.0, 140.0, 174.0})
            {
                const auto estimate = detect(bpm, {});
                expectWithinAbsoluteError(estimate.bpm, bpm, 0.1);
                expectGreaterThan(estimate.confidence, 0.5);
            }
        }

        beginTest("Fractional tempi are resolved precisely");
        {
            expectWithinAbsoluteError(detect(123.37, {}).bpm, 123.37, 0.02);
        }

        beginTest("Every-beat kicks at 174 stay at 174; kick-and-hat at 87 stays at 87");
        {
            expectWithinAbsoluteError(detect(174.0, {}).bpm, 174.0, 0.1);
            expectWithinAbsoluteError(detect(87.0, {}).bpm, 87.0, 0.1);
        }

        beginTest("Half and double tempo are folded into the configured range");
        {
            TempoOptions slow;
            slow.minBpm = 60.0;
            slow.maxBpm = 100.0;
            expectWithinAbsoluteError(detect(174.0, slow).bpm, 87.0, 0.1);
            expectWithinAbsoluteError(detect(128.0, slow).bpm, 64.0, 0.1);

            TempoOptions fast;
            fast.minBpm = 150.0;
            fast.maxBpm = 300.0;
            expectWithinAbsoluteError(detect(92.0, fast).bpm, 184.0, 0.2);
        }

        beginTest("Candidates are the estimate, then half and double tempo");
        {
            const auto estimate = detect(124.0, {});
            expectEquals(static_cast<int>(estimate.candidates.size()), 3);
            if (estimate.candidates.size() == 3)
            {
                expectEquals(estimate.candidates[0].bpm, estimate.bpm);
                const auto a = estimate.candidates[1].bpm, b = estimate.candidates[2].bpm;
                expectWithinAbsoluteError(std::min(a, b), estimate.bpm / 2.0, 1.0e-9);
                expectWithinAbsoluteError(std::max(a, b), estimate.bpm * 2.0, 1.0e-9);
                expect(estimate.candidates[1].score >= estimate.candidates[2].score);
            }
            for (const auto& candidate : estimate.candidates)
                expect(candidate.score >= 0.0 && candidate.score <= 1.0);

            TempoOptions more;
            more.maxCandidates = 5;
            expectEquals(static_cast<int>(detect(124.0, more).candidates.size()), 5);
        }

        beginTest("Silence and short input give no tempo");
        {
            synthetic::DrumTrack spec;
            spec.lengthSeconds = 2.0;
            const auto shortFeatures = FeatureExtractor().extract(synthetic::makeDrumTrack(spec), 44100.0);
            expect(shortFeatures.has_value());
            expect(!TempoDetector().detect(*shortFeatures).isValid());

            juce::AudioBuffer<float> silence(1, 44100 * 10);
            silence.clear();
            const auto silentFeatures = FeatureExtractor().extract(silence, 44100.0);
            expect(silentFeatures.has_value());
            const auto estimate = TempoDetector().detect(*silentFeatures);
            expect(!estimate.isValid());
            expectEquals(estimate.confidence, 0.0);
        }

        beginTest("A set cancel flag stops detection");
        {
            synthetic::DrumTrack spec;
            spec.lengthSeconds = 10.0;
            const auto features = FeatureExtractor().extract(synthetic::makeDrumTrack(spec), 44100.0);
            std::atomic<bool> cancel{true};
            expect(!TempoDetector().detect(*features, &cancel).isValid());
        }
    }

private:
    TempoEstimate detect(double bpm, const TempoOptions& options)
    {
        synthetic::DrumTrack spec;
        spec.bpm = bpm;
        spec.lengthSeconds = 30.0;
        spec.seed = static_cast<juce::int64>(bpm * 100.0);
        const auto features = FeatureExtractor().extract(synthetic::makeDrumTrack(spec), spec.sampleRate);
        expect(features.has_value());
        return features.has_value() ? TempoDetector(options).detect(*features) : TempoEstimate{};
    }
};

static TempoDetectorTests tempoDetectorTests;

} // namespace gedit::dsp::analysis
