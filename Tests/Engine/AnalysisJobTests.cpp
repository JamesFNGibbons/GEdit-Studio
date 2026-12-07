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
            AnalysisJob job(formats, file);
            const auto result = job.getResult();
            core::JobContext context;
            const auto outcome = job.run(context);
            expect(outcome.wasOk(), outcome.getErrorMessage());
            expectWithinAbsoluteError(result->bpm, 124.0, 0.05);
            expectWithinAbsoluteError(result->firstBeatSeconds, spec.firstDownbeat(), 0.01);
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1e-9);
        }

        beginTest("A missing file fails with the decoder's message; cancelling is reported as such");
        {
            AnalysisJob missing(formats, dir.getChild("nope.wav"));
            core::JobContext context;
            expect(missing.run(context).failed());

            AnalysisJob cancelled(formats, file);
            core::JobContext cancelledContext;
            cancelledContext.cancel();
            expect(core::Job::isCancelledResult(cancelled.run(cancelledContext)));
        }
    }
};

static AnalysisJobTests analysisJobTests;

} // namespace gedit::engine
