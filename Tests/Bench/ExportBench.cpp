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

#include "Engine/OfflineRenderer.h"

#include "../Detail/SyntheticArrangement.h"
#include "BenchResults.h"

#include <vector>

namespace gedit::bench
{

/** Export rendering speed: OfflineRenderer::render of an 8-track, 5-minute arrangement (a clip on
    every bar) at 48 kHz, in multiples of real time. Median of 3 runs. */
class ExportBench : public juce::UnitTest
{
public:
    ExportBench() : juce::UnitTest("Export", benchCategory) {}

    static constexpr double rate = 48000.0;
    static constexpr double seconds = 300.0;
    static constexpr int runs = 3;

    void runTest() override
    {
        beginTest("OfflineRenderer, 8 tracks x 5 minutes");
        const auto arrangement = test::makeArrangement(8, seconds, rate);

        engine::OfflineRenderer::Settings settings;
        settings.range = engine::OfflineRenderer::getArrangementRange(*arrangement.snapshot);
        settings.sampleRate = rate;

        std::vector<double> speeds;
        for (int i = 0; i < runs; ++i)
        {
            juce::AudioBuffer<float> out;
            const auto start = std::chrono::steady_clock::now();
            const auto result =
                engine::OfflineRenderer::render(*arrangement.snapshot, arrangement.getSources(), settings, out);
            const auto elapsed = secondsSince(start);
            expect(result.wasOk(), result.getErrorMessage());
            expect(out.getNumSamples() >= static_cast<int>(seconds * rate) - 1);
            speeds.push_back(static_cast<double>(out.getNumSamples()) / rate / elapsed);
        }
        Results::get().add("export.tracks8_5min_x_realtime", Stats::of(speeds).median, "x",
                           "engine::OfflineRenderer: 8 tracks x 5 min at 48 kHz, multiples of real time");
    }
};

static ExportBench exportBench;

} // namespace gedit::bench
