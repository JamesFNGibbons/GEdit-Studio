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

#include "DSP/Analysis/BeatTracker.h"

#include "DSP/Analysis/FeatureExtractor.h"
#include "SyntheticTracks.h"

#include <juce_core/juce_core.h>

namespace gedit::dsp::analysis
{

class BeatTrackerTests : public juce::UnitTest
{
public:
    BeatTrackerTests() : juce::UnitTest("BeatTracker", "GEdit") {}

    void runTest() override
    {
        beginTest("Bar 1 lands on the first accented kick, with and without a lead-in");
        {
            for (const auto bpm : {92.0, 124.0, 174.0})
                for (const auto leadIn : {0.0, 0.4, 2.65})
                {
                    synthetic::DrumTrack spec;
                    spec.bpm = bpm;
                    spec.leadInSeconds = leadIn;
                    const auto grid = track(spec);
                    expect(grid.downbeatFromAccents);
                    expectWithinAbsoluteError(grid.firstDownbeatSeconds, spec.firstDownbeat(), 0.010);
                }
        }

        beginTest("Accents find bar 1 when the music starts mid-bar");
        {
            synthetic::DrumTrack spec;
            spec.bpm = 128.0;
            spec.leadInSeconds = 0.5;
            spec.firstBeatInBar = 2; // the first kick is beat 3; bar 1 starts two beats later
            const auto grid = track(spec);
            expect(grid.downbeatFromAccents);
            expectWithinAbsoluteError(grid.firstDownbeatSeconds, spec.firstDownbeat(), 0.010);
        }

        beginTest("Without accents, bar 1 starts at the first kick");
        {
            synthetic::DrumTrack spec;
            spec.bpm = 124.0;
            spec.leadInSeconds = 0.4;
            spec.accentDownbeats = false;
            spec.firstBeatInBar = 1; // ignored: nothing marks the bar
            const auto grid = track(spec);
            expect(!grid.downbeatFromAccents);
            expectWithinAbsoluteError(grid.firstDownbeatSeconds, spec.leadInSeconds, 0.010);
        }

        beginTest("Beat times follow the grid from 0 s to the end");
        {
            synthetic::DrumTrack spec;
            spec.bpm = 120.0;
            spec.leadInSeconds = 1.2;
            spec.lengthSeconds = 20.0;
            const auto grid = track(spec);
            expectWithinAbsoluteError(grid.beatPeriodSeconds, 0.5, 1.0e-9);
            expect(!grid.beatTimes.empty());
            if (!grid.beatTimes.empty())
            {
                expectWithinAbsoluteError(grid.beatTimes.front(), 0.2, 0.010);
                expect(grid.beatTimes.front() >= 0.0);
                expect(grid.beatTimes.back() <= spec.lengthSeconds);
                expectEquals(static_cast<int>(grid.beatTimes.size()), 40);
            }
        }

        beginTest("Silence or no tempo gives an invalid grid");
        {
            juce::AudioBuffer<float> silence(1, 44100 * 5);
            silence.clear();
            const auto features = FeatureExtractor().extract(silence, 44100.0);
            expect(!BeatTracker().track(*features, 120.0).isValid());

            synthetic::DrumTrack spec;
            spec.lengthSeconds = 5.0;
            const auto drums = FeatureExtractor().extract(synthetic::makeDrumTrack(spec), 44100.0);
            expect(!BeatTracker().track(*drums, 0.0).isValid());
        }
    }

private:
    BeatGridEstimate track(const synthetic::DrumTrack& spec)
    {
        const auto features = FeatureExtractor().extract(synthetic::makeDrumTrack(spec), spec.sampleRate);
        expect(features.has_value());
        return features.has_value() ? BeatTracker().track(*features, spec.bpm) : BeatGridEstimate{};
    }
};

static BeatTrackerTests beatTrackerTests;

} // namespace gedit::dsp::analysis
