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

#include "AI/Separation/Separator.h"
#include "Engine/StemSeparationJob.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../Detail/SyntheticArrangement.h"
#include "../IO/Detail/TestHelpers.h"
#include "BenchResults.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

#if JUCE_MAC
#include <mach/mach.h>
#elif JUCE_LINUX
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace gedit::bench
{

namespace
{
/** The process's resident memory now and its high-water mark, in bytes, or nullopt where it can't
    be read. Apple: task_info(MACH_TASK_BASIC_INFO) resident_size / resident_size_max. Linux (CI):
    /proc/self/statm and getrusage. */
struct ResidentMemory
{
    std::uint64_t current = 0, peak = 0;
};

std::optional<ResidentMemory> readResidentMemory()
{
#if JUCE_MAC
    mach_task_basic_info_data_t info{};
    auto count = static_cast<mach_msg_type_number_t>(MACH_TASK_BASIC_INFO_COUNT);
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS)
        return std::nullopt;
    return ResidentMemory{info.resident_size, info.resident_size_max};
#elif JUCE_LINUX
    // statm's second field is the resident size in pages; ru_maxrss is the high-water mark in KiB.
    const auto fields = juce::StringArray::fromTokens(juce::File("/proc/self/statm").loadFileAsString(), true);
    rusage usage{};
    if (fields.size() < 2 || getrusage(RUSAGE_SELF, &usage) != 0)
        return std::nullopt;
    const auto pageSize = static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
    return ResidentMemory{static_cast<std::uint64_t>(fields[1].getLargeIntValue()) * pageSize,
                          static_cast<std::uint64_t>(usage.ru_maxrss) * 1024u};
#else
    return std::nullopt;
#endif
}

/** Samples the resident size every couple of milliseconds on a thread of its own and keeps the
    largest. resident_size_max can't be reset and covers the whole bench process (earlier benchmarks
    included), so the peak of one job is measured this way, as growth over the size before it. */
class PeakResidentSampler
{
public:
    PeakResidentSampler()
    {
        sample();
        thread = std::thread(
            [this]
            {
                while (!stopped.load())
                {
                    sample();
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
            });
    }

    ~PeakResidentSampler() { stop(); }

    /** Stops sampling and returns the largest resident size seen, in bytes. */
    std::uint64_t stop()
    {
        stopped.store(true);
        if (thread.joinable())
            thread.join();
        sample();
        return peak.load();
    }

private:
    void sample()
    {
        if (const auto memory = readResidentMemory(); memory.has_value())
        {
            auto seen = peak.load();
            while (memory->current > seen && !peak.compare_exchange_weak(seen, memory->current))
            {
            }
        }
    }

    std::atomic<bool> stopped{false};
    std::atomic<std::uint64_t> peak{0};
    std::thread thread;
};

/** Six stems, each a different share of the mix, streamed in 8-second chunks like a real model's
    window: what the job itself costs in memory, without a network. */
class FakeSixStemSeparator final : public ai::Separator
{
public:
    static constexpr int chunk = 352800; // 8 s at 44.1 kHz

    juce::String getModelId() const override { return "bench-fake-6"; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<ai::Stem> getStems() const override
    {
        return {ai::Stem::vocals, ai::Stem::drums, ai::Stem::bass, ai::Stem::other, ai::Stem::guitar, ai::Stem::piano};
    }
    juce::String getProviderDescription() const override { return "Fake"; }

    juce::Result separate(const juce::AudioBuffer<float>&, std::vector<juce::AudioBuffer<float>>&,
                          const std::atomic<bool>*, const Progress&) override
    {
        return juce::Result::fail("The bench separator only streams.");
    }

    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress& progress) override
    {
        static constexpr float gains[] = {0.3f, 0.2f, 0.15f, 0.1f, 0.1f, 0.15f};
        juce::AudioBuffer<float> mix(2, chunk);
        std::vector<juce::AudioBuffer<float>> stems(6, juce::AudioBuffer<float>(2, chunk));
        for (int position = 0; position < length; position += chunk)
        {
            if (cancel != nullptr && cancel->load())
                return juce::Result::fail("Cancelled.");
            const auto count = std::min(chunk, length - position);
            if (const auto read = readMix(mix, 0, count); read.failed())
                return read;
            for (size_t s = 0; s < stems.size(); ++s)
                for (int c = 0; c < 2; ++c)
                {
                    stems[s].copyFrom(c, 0, mix, c, 0, count);
                    stems[s].applyGain(c, 0, count, gains[s]);
                }
            if (const auto written = writeStems(stems, 0, count); written.failed())
                return written;
            if (progress)
                progress(static_cast<double>(position + count) / static_cast<double>(length));
        }
        return juce::Result::ok();
    }
};

constexpr double megabyte = 1024.0 * 1024.0;
} // namespace

/** Memory: engine::StemSeparationJob splitting a 10-minute 16-bit 44.1 kHz stereo WAV into six
    float32 stems with a fake streaming separator (8-second window), so the number is the job's own
    cost: reading, writing and the windows, not a model. Reports the peak growth in resident memory
    over the job (sampled every 2 ms) and the run time.

    For scale: before the job streamed (issue #102) it held the decoded track, the mix at the model's
    rate, every stem at the model's rate and one at the source's rate, about 1.5 GB for this case. */
class SeparationBench : public juce::UnitTest
{
public:
    SeparationBench() : juce::UnitTest("Separation", benchCategory) {}

    static constexpr double fileRate = 44100.0;
    static constexpr double fileSeconds = 600.0;

    void runTest() override
    {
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

        beginTest("StemSeparationJob, 6 stems of a 10-minute track");
        const auto before = readResidentMemory();
        if (!before.has_value())
        {
            logMessage("Resident memory can't be measured on this platform; skipping.");
            return;
        }

        engine::StemSeparationOptions options;
        options.cacheFolder = dir.getChild("Stems");
        options.modelId = "bench-fake-6";
        options.makeSeparator = [](ai::StemQuality, std::unique_ptr<ai::Separator>& separator)
        {
            separator = std::make_unique<FakeSixStemSeparator>();
            return juce::Result::ok();
        };
        const engine::StemSeparationRequest request{
            file,
            ai::StemQuality::fast,
            {ai::Stem::vocals, ai::Stem::drums, ai::Stem::bass, ai::Stem::other, ai::Stem::guitar, ai::Stem::piano}};

        core::JobContext context;
        PeakResidentSampler sampler;
        const auto start = std::chrono::steady_clock::now();
        const auto result = engine::StemSeparationJob::separate(request, options, context);
        const auto elapsed = secondsSince(start);
        const auto peak = sampler.stop();
        expect(result.result.wasOk(), result.result.getErrorMessage());
        expectEquals(static_cast<int>(result.stems.size()), 6);

        const auto growth = std::max(0.0, static_cast<double>(peak) - static_cast<double>(before->current));
        Results::get().add("separation.fake_10min_6stems_peak_rss_mb", growth / megabyte, "MB",
                           "engine::StemSeparationJob: peak resident growth, 10 min into 6 stems (fake separator)");
        Results::get().add("separation.fake_10min_6stems_s", elapsed, "s",
                           "engine::StemSeparationJob: 10 min into 6 float32 stems (fake separator), run time");
        if (const auto after = readResidentMemory(); after.has_value())
            Results::get().add("separation.process_peak_rss_mb", static_cast<double>(after->peak) / megabyte, "MB",
                               "resident_size_max of the bench process so far (all benchmarks; for information)");
    }
};

static SeparationBench separationBench;

} // namespace gedit::bench
