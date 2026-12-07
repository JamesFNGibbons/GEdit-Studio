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

#include "DSP/Analysis/TrackAnalyser.h"

#include "SyntheticTracks.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <vector>

namespace gedit::dsp::analysis
{

class TrackAnalyserTests : public juce::UnitTest
{
public:
    TrackAnalyserTests() : juce::UnitTest("TrackAnalyser", "GEdit") {}

    void runTest() override
    {
        beginTest("Tempo and bar 1 of drum loops, with and without a lead-in");
        {
            for (const auto bpm : {92.0, 100.0, 124.0, 128.0, 140.0, 174.0})
                for (const auto leadIn : {0.0, 0.37})
                {
                    synthetic::DrumTrack spec;
                    spec.bpm = bpm;
                    spec.leadInSeconds = leadIn;
                    spec.seed = static_cast<juce::int64>(bpm * 10.0 + leadIn * 100.0);
                    checkTrack(spec);
                }
        }

        beginTest("A lead-in longer than a bar puts bar 1 on the first kick");
        {
            synthetic::DrumTrack spec;
            spec.bpm = 128.0;
            spec.leadInSeconds = 3.1;
            checkTrack(spec);
        }

        beginTest("Stereo audio at 48 kHz");
        {
            synthetic::DrumTrack spec;
            spec.bpm = 126.0;
            spec.leadInSeconds = 0.25;
            spec.sampleRate = 48000.0;
            spec.channels = 2;
            checkTrack(spec);
        }

        beginTest("Silence fails cleanly");
        {
            juce::AudioBuffer<float> silence(2, 44100 * 10);
            silence.clear();
            TrackAnalysis analysis;
            const auto result = analyseTrack(silence, 44100.0, {}, analysis);
            expect(result.failed());
            expect(!analysis.hasTempo());
        }

        beginTest("Empty and very short input fail cleanly");
        {
            TrackAnalysis analysis;
            expect(analyseTrack(juce::AudioBuffer<float>(), 44100.0, {}, analysis).failed());

            synthetic::DrumTrack spec;
            spec.lengthSeconds = 0.5;
            expect(analyseTrack(synthetic::makeDrumTrack(spec), 44100.0, {}, analysis).failed());
            expect(analyseTrack(synthetic::makeDrumTrack(spec), 0.0, {}, analysis).failed());
        }

        beginTest("Too few beats gives no tempo rather than a wrong one");
        {
            synthetic::DrumTrack spec;
            spec.lengthSeconds = 2.0;
            TrackAnalysis analysis;
            expect(analyseTrack(synthetic::makeDrumTrack(spec), 44100.0, {}, analysis).wasOk());
            expect(!analysis.hasTempo());
            expectEquals(analysis.tempoConfidence, 0.0);
        }

        beginTest("Noise has low tempo confidence");
        {
            synthetic::DrumTrack spec;
            spec.lengthSeconds = 20.0;
            spec.offbeatHats = false;
            auto buffer = synthetic::makeDrumTrack(spec);
            juce::Random random(7);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample(0, i, 0.3f * (random.nextFloat() * 2.0f - 1.0f));

            TrackAnalysis analysis;
            expect(analyseTrack(buffer, 44100.0, {}, analysis).wasOk());
            expectLessThan(analysis.tempoConfidence, 0.1);
        }

        beginTest("Cancellation stops the analysis");
        {
            synthetic::DrumTrack spec;
            const auto buffer = synthetic::makeDrumTrack(spec);
            std::atomic<bool> cancel{true};
            TrackAnalysis analysis;
            analysis.bpm = 1.0;
            const auto result = analyseTrack(buffer, 44100.0, {}, analysis, &cancel);
            expect(result.failed());
            expectEquals(result.getErrorMessage(), juce::String("Analysis was cancelled."));
            expectEquals(analysis.bpm, 1.0); // the result is left untouched
        }

        beginTest("Progress rises steadily to 1");
        {
            synthetic::DrumTrack spec;
            spec.lengthSeconds = 8.0;
            std::vector<float> reported;
            TrackAnalysis analysis;
            expect(analyseTrack(synthetic::makeDrumTrack(spec), 44100.0, {}, analysis, nullptr,
                                [&reported](float p) { reported.push_back(p); })
                       .wasOk());
            expect(reported.size() > 5, "expected several progress steps");
            expect(std::is_sorted(reported.begin(), reported.end()), "progress went backwards");
            expect(!reported.empty() && juce::exactlyEqual(reported.back(), 1.0f));
        }

        beginTest("The options fingerprint tells options apart");
        {
            const AnalysisOptions defaults;
            expectEquals(defaults.getFingerprint(), AnalysisOptions{}.getFingerprint());
            expectEquals(defaults.getFingerprint().length(), 16);
            auto other = defaults;
            other.detectKey = false;
            expect(other.getFingerprint() != defaults.getFingerprint());
            other = defaults;
            other.beats.beatsPerBar = 3;
            expect(other.getFingerprint() != defaults.getFingerprint());
        }
    }

private:
    void checkTrack(const synthetic::DrumTrack& spec)
    {
        TrackAnalysis analysis;
        const auto result = analyseTrack(synthetic::makeDrumTrack(spec), spec.sampleRate, {}, analysis);
        expect(result.wasOk(), result.getErrorMessage());

        const auto bpmError = analysis.bpm - spec.bpm;
        const auto beatError = analysis.firstBeatSeconds - spec.firstDownbeat();
        logMessage(juce::String::formatted("  %.2f BPM, lead-in %.2f s: found %.3f BPM (error %+.3f, confidence %.2f), "
                                           "bar 1 at %.4f s (error %+.1f ms)",
                                           spec.bpm, spec.leadInSeconds, analysis.bpm, bpmError,
                                           analysis.tempoConfidence, analysis.firstBeatSeconds, beatError * 1000.0));

        expectWithinAbsoluteError(analysis.bpm, spec.bpm, 0.1);
        expectWithinAbsoluteError(analysis.firstBeatSeconds, spec.firstDownbeat(), 0.010);
        expectGreaterThan(analysis.tempoConfidence, 0.3);
        expect(!analysis.beatTimes.empty());
        expect(analysis.tempoCandidates.size() >= 2);
        if (!analysis.tempoCandidates.empty())
            expectEquals(analysis.tempoCandidates.front().bpm, analysis.bpm);
    }
};

static TrackAnalyserTests trackAnalyserTests;

} // namespace gedit::dsp::analysis
