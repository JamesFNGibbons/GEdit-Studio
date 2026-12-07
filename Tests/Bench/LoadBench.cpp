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
#include "IO/AudioDecoder.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../Detail/SyntheticArrangement.h"
#include "../IO/Detail/TestHelpers.h"
#include "BenchResults.h"

#include <functional>
#include <vector>

namespace gedit::bench
{

/** Load time: a 10-minute 16-bit 44.1 kHz stereo WAV (written to a temp folder first) decoded by
    io::AudioDecoder at its own rate and resampled to 48 kHz, and by engine::DecodeJob, the
    background job the app runs when a file is dropped or opened. Each is the median of 3 runs. */
class LoadBench : public juce::UnitTest
{
public:
    LoadBench() : juce::UnitTest("Load", benchCategory) {}

    static constexpr double fileRate = 44100.0;
    static constexpr double deviceRate = 48000.0;
    static constexpr double fileSeconds = 600.0;
    static constexpr int runs = 3;

    void runTest() override
    {
        // Created here rather than with the test object, which is constructed before JUCE is initialised.
        io::AudioFormats formats;
        io::TestDirectory dir;
        const auto file = dir.getChild("ten-minutes.wav");

        beginTest("Write the test file");
        {
            io::AudioExportSettings settings;
            settings.bitDepth = 16;
            const auto written =
                io::AudioFileWriter(formats).write(test::makeMusic(fileSeconds, fileRate), fileRate, settings, file);
            expect(written.wasOk(), written.getErrorMessage());
            if (written.failed())
                return;
        }

        const io::AudioDecoder decoder(formats);

        beginTest("AudioDecoder at the file's rate");
        record("load.decode_10min_s", "io::AudioDecoder: 10-min 16-bit WAV at its own rate (44.1 kHz)",
               [&]
               {
                   io::DecodedAudio decoded;
                   return decoder.decode(file, 0.0, decoded);
               });

        beginTest("AudioDecoder resampled to 48 kHz");
        record("load.decode_resample_10min_s", "io::AudioDecoder: 10-min WAV resampled 44.1 -> 48 kHz",
               [&]
               {
                   io::DecodedAudio decoded;
                   return decoder.decode(file, deviceRate, decoded);
               });

        beginTest("DecodeJob at 48 kHz");
        record("load.decodejob_10min_s", "engine::DecodeJob: the app's load path for a 10-min WAV at 48 kHz",
               [&]
               {
                   engine::DecodeJob job(formats, file, deviceRate);
                   core::JobContext context;
                   return job.run(context);
               });
    }

private:
    void record(const juce::String& name, const juce::String& description, const std::function<juce::Result()>& load)
    {
        std::vector<double> seconds;
        for (int i = 0; i < runs; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            const auto result = load();
            seconds.push_back(secondsSince(start));
            expect(result.wasOk(), result.getErrorMessage());
        }
        Results::get().add(name, Stats::of(seconds).median, "s", description);
    }
};

static LoadBench loadBench;

} // namespace gedit::bench
