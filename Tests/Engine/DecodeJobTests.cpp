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

#include "Engine/DecodeJob.h"

#include "IO/AudioFileWriter.h"

#include "../IO/Detail/TestHelpers.h"

namespace gedit::engine
{

class DecodeJobTests : public juce::UnitTest
{
public:
    DecodeJobTests() : juce::UnitTest("DecodeJob", "GEdit") {}

    void runTest() override
    {
        io::AudioFormats formats;
        io::TestDirectory dir;

        const auto file = dir.getChild("tone.wav");
        io::AudioExportSettings settings;
        settings.bitDepth = 24;
        expect(io::AudioFileWriter(formats)
                   .write(io::makeSines({220.0, 330.0}, 132300, 44100.0, 0.5f), 44100.0, settings, file)
                   .wasOk());

        beginTest("Decodes at the target rate with progress, keeping the file's length");
        {
            DecodeJob job(formats, file, 48000.0);
            expect(job.getName().contains("tone.wav"));
            const auto result = job.getResult();
            core::JobContext context;
            const auto outcome = job.run(context);
            expect(outcome.wasOk(), outcome.getErrorMessage());
            expect(result->audio != nullptr);
            expectWithinAbsoluteError(result->audio->sampleRate, 48000.0, 1.0e-9);
            expectEquals(result->audio->buffer.getNumChannels(), 2);
            expectWithinAbsoluteError(static_cast<double>(result->audio->buffer.getNumSamples()), 3.0 * 48000.0, 2.0);
            expectWithinAbsoluteError(result->lengthSeconds, 3.0, 1.0e-9);
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1.0e-12);
        }

        beginTest("A rate of 0 keeps the file's own rate");
        {
            DecodeJob job(formats, file, 0.0);
            core::JobContext context;
            expect(job.run(context).wasOk());
            expectWithinAbsoluteError(job.getResult()->audio->sampleRate, 44100.0, 1.0e-9);
        }

        beginTest("Audio handed in up front is the result, without decoding");
        {
            DecodedSource cached;
            auto audio = std::make_shared<SourceAudio>();
            audio->buffer.setSize(2, 10);
            audio->sampleRate = 12345.0;
            cached.audio = audio;
            cached.lengthSeconds = 7.0;
            DecodeJob job(formats, dir.getChild("not-even-there.wav"), 48000.0, cached);
            core::JobContext context;
            expect(job.run(context).wasOk());
            expect(job.getResult()->audio == cached.audio);
            expectWithinAbsoluteError(job.getResult()->lengthSeconds, 7.0, 1.0e-12);
        }

        beginTest("A missing file fails with a message naming it");
        {
            DecodeJob job(formats, dir.getChild("missing.wav"), 48000.0);
            core::JobContext context;
            const auto outcome = job.run(context);
            expect(outcome.failed());
            expect(!core::Job::isCancelledResult(outcome));
            expect(outcome.getErrorMessage().contains("missing.wav"));
            expect(job.getResult()->audio == nullptr);
        }

        beginTest("Cancelling is reported as such and leaves no result");
        {
            DecodeJob job(formats, file, 48000.0);
            core::JobContext context;
            context.cancel();
            expect(core::Job::isCancelledResult(job.run(context)));
            expect(job.getResult()->audio == nullptr);
        }
    }
};

static DecodeJobTests decodeJobTests;

} // namespace gedit::engine
