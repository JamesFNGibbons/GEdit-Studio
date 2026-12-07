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

#include "Engine/ArrangementRenderer.h"

#include "../Detail/AllocationCounter.h"
#include "../Detail/SyntheticArrangement.h"
#include "BenchResults.h"

#include <array>
#include <vector>

namespace gedit::bench
{

/** The audio callback's cost: ArrangementRenderer::render for one 512-sample block at 48 kHz, the
    way AudioEngine calls it, for 1, 8 and 32 tracks with a clip on every bar. Each block is timed on
    its own; the p99 as a share of the block's duration is the real-time budget. */
class RenderBench : public juce::UnitTest
{
public:
    RenderBench() : juce::UnitTest("Render", benchCategory) {}

    static constexpr double rate = 48000.0;
    static constexpr int blockSize = 512;
    static constexpr double renderSeconds = 120.0;
    static constexpr int warmUpBlocks = 200;

    void runTest() override
    {
        for (const int tracks : std::array<int, 3>{1, 8, 32})
        {
            beginTest(juce::String(tracks) + " tracks");
            measure(tracks);
        }
    }

    void measure(int numTracks)
    {
        const auto arrangement = test::makeArrangement(numTracks, renderSeconds + 10.0, rate);
        const auto& snapshot = *arrangement.snapshot;

        engine::RenderScratch scratch;
        scratch.prepare(blockSize, numTracks);
        juce::AudioBuffer<float> out(2, blockSize);
        const engine::ArrangementRenderer::Options options{rate, false, {}};

        double position = 0.0;
        for (int i = 0; i < warmUpBlocks; ++i)
        {
            out.clear();
            position = engine::ArrangementRenderer::render(snapshot, arrangement.getSources(), scratch, out, 0,
                                                           blockSize, position, options);
        }

        const int numBlocks = static_cast<int>(renderSeconds * rate / blockSize);
        std::vector<double> micros;
        micros.reserve(static_cast<size_t>(numBlocks));
        position = 0.0;
        std::int64_t allocations = 0;
        {
            test::ScopedAllocationCounter counter;
            for (int i = 0; i < numBlocks; ++i)
            {
                out.clear();
                const auto start = std::chrono::steady_clock::now();
                position = engine::ArrangementRenderer::render(snapshot, arrangement.getSources(), scratch, out, 0,
                                                               blockSize, position, options);
                micros.push_back(secondsSince(start) * 1.0e6);
            }
            counter.stop();
            allocations = counter.getAllocations() + counter.getFrees(); // micros was reserved up front
        }
        expect(out.getMagnitude(0, blockSize) > 0.0f, "the render made sound");

        const auto stats = Stats::of(std::move(micros));
        const double blockMicros = blockSize / rate * 1.0e6;
        const auto prefix = "render.tracks" + juce::String(numTracks) + ".";
        const auto what = juce::String(numTracks) + " track(s), 512-sample block at 48 kHz";
        auto& results = Results::get();
        results.add(prefix + "median_us", stats.median, "us", "render(): median per block, " + what);
        results.add(prefix + "p99_us", stats.p99, "us", "render(): 99th percentile per block, " + what);
        results.add(prefix + "max_us", stats.max, "us", "render(): slowest block, " + what);
        results.add(prefix + "p99_pct_of_block", 100.0 * stats.p99 / blockMicros, "%",
                    "render(): p99 as a share of the block's duration (" + juce::String(blockMicros, 1) + " us)");
        results.add(prefix + "heap_ops", static_cast<double>(allocations), "count",
                    "operator new/delete calls inside render() (must be 0)");
    }
};

static RenderBench renderBench;

} // namespace gedit::bench
