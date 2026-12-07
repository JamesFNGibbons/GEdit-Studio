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
#include "Engine/AnalysisJob.h"
#include "IO/Analysis/AnalysisCache.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../Detail/SyntheticArrangement.h"
#include "../IO/Detail/TestHelpers.h"
#include "BenchResults.h"

#include <array>
#include <chrono>
#include <utility>
#include <vector>

namespace gedit::bench
{

/** Tempo, beat grid and key analysis (dsp::analysis::TrackAnalyser, what AnalysisJob runs after a
    load) of a 5-minute synthetic 120 BPM track at 44.1 kHz, median of 3 runs; then engine::AnalysisJob
    on the same track as a 16-bit WAV, cold (decode, analyse, save to io::AnalysisCache) and from the cache.
    GEDIT_BENCH_ANALYSIS_FILE=<audio file> times the job on that file as well (logged, not a metric). */
class AnalysisBench : public juce::UnitTest
{
public:
    AnalysisBench() : juce::UnitTest("Analysis", benchCategory) {}

    static constexpr double rate = 44100.0;
    static constexpr double seconds = 300.0;
    static constexpr int runs = 3;

    void runTest() override
    {
        beginTest("TrackAnalyser on 5 minutes");
        const auto audio = test::makeMusic(seconds, rate);
        const dsp::analysis::TrackAnalyser analyser;

        std::vector<double> times;
        for (int i = 0; i < runs; ++i)
        {
            dsp::analysis::TrackAnalysis analysis;
            const auto start = std::chrono::steady_clock::now();
            const auto result = analyser.analyse(audio, rate, analysis);
            times.push_back(secondsSince(start));
            expect(result.wasOk(), result.getErrorMessage());
            expectWithinAbsoluteError(analysis.bpm, 120.0, 1.0, "the synthetic track is 120 BPM");
        }
        Results::get().add("analysis.track_5min_s", Stats::of(times).median, "s",
                           "dsp::analysis::TrackAnalyser: tempo, beat grid and key of a 5-min track");

        beginTest("AnalysisJob on 5 minutes: cold, then from the cache");
        {
            io::AudioFormats formats;
            io::TestDirectory dir;
            const auto file = dir.getChild("five-minutes.wav");
            io::AudioExportSettings settings;
            settings.bitDepth = 16;
            const auto written = io::AudioFileWriter(formats).write(audio, rate, settings, file);
            expect(written.wasOk(), written.getErrorMessage());
            if (written.failed())
                return;

            const auto [cold, cached] = timeJob(formats, file, dir.getChild("Analysis"));
            Results::get().add("analysis.job_cold_5min_s", cold, "s",
                               "engine::AnalysisJob on a 5-min WAV with an empty cache: decode, analyse, save");
            Results::get().add("analysis.job_cached_5min_s", cached, "s",
                               "engine::AnalysisJob on the same WAV again: content hash and cache hit");
        }

        if (const auto path = juce::SystemStats::getEnvironmentVariable("GEDIT_BENCH_ANALYSIS_FILE", {});
            path.isNotEmpty() && juce::File(path).existsAsFile())
        {
            beginTest("AnalysisJob on " + juce::File(path).getFileName());
            io::AudioFormats formats;
            io::TestDirectory dir;
            const auto [cold, cached] = timeJob(formats, juce::File(path), dir.getChild("Analysis"));
            logMessage("  cold " + juce::String(cold * 1000.0, 1) + " ms, from the cache " +
                       juce::String(cached * 1000.0, 1) + " ms");
        }
    }

private:
    /** Seconds for a cold AnalysisJob on `file` with an empty cache in `cacheFolder`, then for a second one. */
    std::pair<double, double> timeJob(io::AudioFormats& formats, const juce::File& file, const juce::File& cacheFolder)
    {
        const io::AnalysisCache cache(cacheFolder);
        std::array<double, 2> times{};
        for (size_t i = 0; i < times.size(); ++i)
        {
            engine::AnalysisJob job(formats, &cache, file);
            core::JobContext context;
            const auto start = std::chrono::steady_clock::now();
            const auto result = job.run(context);
            times[i] = secondsSince(start);
            expect(result.wasOk(), result.getErrorMessage());
            expect(job.wasFromCache() == (i == 1));
        }
        return {times[0], times[1]};
    }
};

static AnalysisBench analysisBench;

} // namespace gedit::bench
