/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include "Engine/RestoreAssessmentJob.h"

#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../IO/Detail/TestHelpers.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace gedit::engine
{

class RestoreAssessmentJobTests : public juce::UnitTest
{
public:
    RestoreAssessmentJobTests() : juce::UnitTest("RestoreAssessmentJob", "GEdit") {}

    io::AudioFormats formats;

    void runTest() override
    {
        io::TestDirectory folder;
        const double rate = 48000.0;
        const int length = 48000 * 2 + 77;
        const auto source = folder.getChild("tape.wav");
        {
            io::AudioExportSettings settings;
            settings.bitDepth = 32;
            const auto written =
                io::AudioFileWriter(formats).write(io::makeSines({100.0, 100.0}, length, rate), rate, settings, source);
            expect(written.wasOk(), written.getErrorMessage());
        }

        // A fake assessor: reads the whole file in blocks, out of order (second half first), and
        // reports its peak as the "noise floor" and the read length as clicks.
        juce::int64 samplesRead = 0;
        RestoreAssessmentOptions options;
        options.assess = [&samplesRead](const RestoreRead& read, juce::int64 total, int numChannels, double sampleRate,
                                        const RestoreKeepGoing& keepGoing)
        {
            dsp::QualityReport report{};
            juce::AudioBuffer<float> block(numChannels, 4096);
            float peak = 0.0f;
            const auto half = total / 2;
            for (const auto [from, to] : {std::pair{half, total}, std::pair{static_cast<juce::int64>(0), half}})
                for (auto position = from; position < to; position += 4096)
                {
                    const auto count = static_cast<int>(std::min<juce::int64>(4096, to - position));
                    if (read(block, position, count).failed())
                        return report;
                    peak = juce::jmax(peak, block.getMagnitude(0, count));
                    samplesRead += count;
                    if (!keepGoing(0.5f))
                        return report;
                }
            report.noiseFloorDb = juce::Decibels::gainToDecibels(peak);
            report.clicksPerMinute = static_cast<float>(sampleRate);
            report.sourceGuess = "Fake";
            report.overallScore = 73.0f;
            report.findings = {"A finding"};
            report.problemRegions = {{1.0f, 1.5f}};
            return report;
        };

        beginTest("The assessor reads the whole file, in any order, and its report comes back");
        {
            core::JobContext context;
            const auto result = RestoreAssessmentJob::assess(source, options, context);
            expect(result.result.wasOk(), result.result.getErrorMessage());
            expect(result.audioFile == source);
            expectEquals(samplesRead, static_cast<juce::int64>(length));
            expectWithinAbsoluteError(result.report.noiseFloorDb, juce::Decibels::gainToDecibels(0.5f), 0.01f);
            expectEquals(result.report.clicksPerMinute, 48000.0f);
            expectEquals(result.report.sourceGuess, juce::String("Fake"));
            expectEquals(result.report.overallScore, 73.0f);
            expectEquals(result.report.findings.size(), static_cast<size_t>(1));
            expectEquals(result.report.problemRegions.size(), static_cast<size_t>(1));
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1e-9);
        }

        beginTest("A cancelled assessment reports cancellation");
        {
            core::JobContext context;
            context.cancel();
            const auto result = RestoreAssessmentJob::assess(source, options, context);
            expect(core::Job::isCancelledResult(result.result));
            expect(result.report.findings.empty());
        }

        beginTest("A missing file fails clearly");
        {
            core::JobContext context;
            const auto result = RestoreAssessmentJob::assess(folder.getChild("gone.wav"), options, context);
            expect(result.result.failed() && !core::Job::isCancelledResult(result.result));
            expect(result.result.getErrorMessage().contains("gone.wav"));
        }
    }
};

static RestoreAssessmentJobTests restoreAssessmentJobTests;

} // namespace gedit::engine
