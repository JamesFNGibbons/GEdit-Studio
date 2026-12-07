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

#include "Engine/AnalysisJob.h"

#include "IO/AudioFileWriter.h"

#include "../DSP/Analysis/SyntheticTracks.h"
#include "../IO/Detail/TestHelpers.h"

#include <algorithm>
#include <vector>

namespace gedit::engine
{

class AnalysisJobTests : public juce::UnitTest
{
public:
    AnalysisJobTests() : juce::UnitTest("AnalysisJob", "GEdit") {}

    void runTest() override
    {
        io::AudioFormats formats;
        io::TestDirectory dir;

        dsp::analysis::synthetic::DrumTrack spec;
        spec.bpm = 124.0;
        spec.leadInSeconds = 0.4;
        spec.lengthSeconds = 20.0;
        spec.channels = 2;
        const auto file = dir.getChild("loop.wav");
        io::AudioExportSettings settings;
        settings.bitDepth = 24;
        expect(io::AudioFileWriter(formats)
                   .write(dsp::analysis::synthetic::makeDrumTrack(spec), spec.sampleRate, settings, file)
                   .wasOk());

        beginTest("Decodes the file and finds tempo and bar 1");
        {
            AnalysisJob job(formats, nullptr, file);
            const auto result = job.getResult();
            core::JobContext context;
            const auto outcome = job.run(context);
            expect(outcome.wasOk(), outcome.getErrorMessage());
            expectWithinAbsoluteError(result->bpm, 124.0, 0.05);
            expectWithinAbsoluteError(result->firstBeatSeconds, spec.firstDownbeat(), 0.01);
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1e-9);
            expect(!job.wasFromCache());
        }

        beginTest("A cache miss analyses with real progress and saves; a hit returns the same result without decoding");
        {
            const io::AnalysisCache cache(dir.getChild("Analysis"));

            AnalysisJob cold(formats, &cache, file);
            std::vector<double> coldProgress;
            core::JobContext coldContext([&] { coldProgress.push_back(coldContext.getProgress()); });
            const auto coldStart = juce::Time::getMillisecondCounterHiRes();
            expect(cold.run(coldContext).wasOk());
            const auto coldMs = juce::Time::getMillisecondCounterHiRes() - coldStart;
            expect(!cold.wasFromCache());
            expect(cache.getFileFor(*io::ContentHash::ofFile(file)).existsAsFile());

            expect(std::is_sorted(coldProgress.begin(), coldProgress.end()), "progress went backwards");
            const auto countIn = [&coldProgress](double low, double high)
            {
                return std::count_if(coldProgress.begin(), coldProgress.end(),
                                     [low, high](double p) { return p > low && p < high; });
            };
            expect(countIn(0.0, 0.4) >= 2, "expected decoding progress below 0.4");
            expect(countIn(0.4, 1.0) >= 10, "expected the analyser's own progress between 0.4 and 1");
            expectWithinAbsoluteError(coldContext.getProgress(), 1.0, 1e-9);

            // A copy under another name has the same content, so it hits.
            const auto copy = dir.getChild("renamed copy.wav");
            expect(file.copyFileTo(copy));
            AnalysisJob warm(formats, &cache, copy);
            std::vector<double> warmProgress;
            core::JobContext warmContext([&] { warmProgress.push_back(warmContext.getProgress()); });
            const auto warmStart = juce::Time::getMillisecondCounterHiRes();
            expect(warm.run(warmContext).wasOk());
            const auto warmMs = juce::Time::getMillisecondCounterHiRes() - warmStart;
            expect(warm.wasFromCache());
            logMessage("  cold analysis " + juce::String(coldMs, 1) + " ms, cache hit " + juce::String(warmMs, 1) +
                       " ms");

            // No decoding or analysis progress: straight to done.
            expect(std::none_of(warmProgress.begin(), warmProgress.end(), [](double p) { return p > 0.0 && p < 1.0; }));
            expectWithinAbsoluteError(warmContext.getProgress(), 1.0, 1e-9);

            const auto& a = *cold.getResult();
            const auto& b = *warm.getResult();
            JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // a cached result must be identical
            expect(a.bpm == b.bpm && a.tempoConfidence == b.tempoConfidence);
            expect(a.firstBeatSeconds == b.firstBeatSeconds && a.beatTimes == b.beatTimes);
            expect(a.downbeatFromAccents == b.downbeatFromAccents && a.downbeatConfidence == b.downbeatConfidence);
            expect(a.audioStartSeconds == b.audioStartSeconds);
            expect(a.key == b.key && a.keyConfidence == b.keyConfidence);
            expect(a.tempoCandidates.size() == b.tempoCandidates.size());
            JUCE_END_IGNORE_WARNINGS_GCC_LIKE

            // Other options miss the cache and are analysed afresh.
            dsp::analysis::AnalysisOptions noKey;
            noKey.detectKey = false;
            AnalysisJob other(formats, &cache, file, noKey);
            core::JobContext otherContext;
            expect(other.run(otherContext).wasOk());
            expect(!other.wasFromCache());
            expect(!other.getResult()->key.has_value());
        }

        beginTest("A missing file fails with the decoder's message; cancelling is reported as such");
        {
            const io::AnalysisCache cache(dir.getChild("Analysis"));
            for (const auto* c : {static_cast<const io::AnalysisCache*>(nullptr), &cache})
            {
                AnalysisJob missing(formats, c, dir.getChild("nope.wav"));
                core::JobContext context;
                expect(missing.run(context).failed());
            }

            AnalysisJob cancelled(formats, nullptr, file);
            core::JobContext cancelledContext;
            cancelledContext.cancel();
            expect(core::Job::isCancelledResult(cancelled.run(cancelledContext)));
        }
    }
};

static AnalysisJobTests analysisJobTests;

} // namespace gedit::engine
