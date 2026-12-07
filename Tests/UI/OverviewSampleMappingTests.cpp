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

#include "UI/Overview/OverviewSampleMapping.h"

#include <cmath>
#include <vector>

namespace gedit::ui
{

class OverviewSampleMappingTests : public juce::UnitTest
{
public:
    OverviewSampleMappingTests() : juce::UnitTest("OverviewSampleMapping", "GEdit") {}

    void runTest() override
    {
        using Style = OverviewSampleMapping::Style;
        constexpr double rate = 48000.0;
        constexpr double secondsPerBeat = 0.5; // 120 BPM
        constexpr double binSeconds = 0.0025;

        // An overview 1250 logical px wide on a 2x display, following an arrangement view of
        // `seconds` starting at 43.1 s.
        const auto layoutShowing = [&](double seconds)
        {
            OverviewLayout layout;
            layout.totalBeats = 400.0;
            layout.width = 1250.0;
            layout.viewStart = 43.1 / secondsPerBeat;
            layout.viewLength = seconds / secondsPerBeat;
            return layout;
        };
        constexpr double scale = 2.0;
        const auto mappingFor = [&](const OverviewLayout& layout)
        { return OverviewSampleMapping::fromLayout(layout, secondsPerBeat, 2500, rate); };

        beginTest("The style follows the zoom: bins, then min/max columns, then a line through the samples");
        {
            expect(mappingFor(layoutShowing(200.0)).styleFor(binSeconds) == Style::bins);
            expect(mappingFor(layoutShowing(2500 * binSeconds)).styleFor(binSeconds) == Style::bins); // 1 px/bin
            expect(mappingFor(layoutShowing(4.0)).styleFor(binSeconds) == Style::minMax);
            expect(mappingFor(layoutShowing(2500.0 / rate)).styleFor(binSeconds) == Style::minMax); // 1 sample/px
            expect(mappingFor(layoutShowing(0.02)).styleFor(binSeconds) == Style::line);
            expect(!mappingFor(layoutShowing(0.5)).showsSampleDots());
            expect(mappingFor(layoutShowing(0.005)).showsSampleDots());
            expect(OverviewSampleMapping{}.styleFor(binSeconds) == Style::bins);
        }

        beginTest("A click at a known sample lands at its x on the grid, at every deep zoom");
        {
            // A click at timeline sample 2 070 123 (43.1275625 s), the rest silence.
            constexpr juce::int64 click = 2'070'123;
            constexpr juce::int64 bufferStart = 1'900'000;
            std::vector<float> left(500'000, 0.0f), right(500'000, 0.0f);
            left[static_cast<size_t>(click - bufferStart)] = 0.9f;
            right[static_cast<size_t>(click - bufferStart)] = -0.5f;

            for (const auto seconds : {4.0, 0.5, 0.1, 0.05, 0.01})
            {
                const auto layout = layoutShowing(seconds);
                const auto mapping = mappingFor(layout);
                // Exactly where the overview's grid (OverviewLayout, logical px) puts that time.
                const auto gridX = layout.beatToX(static_cast<double>(click) / rate / secondsPerBeat) * scale;
                expectWithinAbsoluteError(mapping.sampleToX(click), gridX, 1.0e-6);
                const auto column = mapping.columnOf(click);
                expectEquals(column, static_cast<juce::int64>(std::floor(gridX)));

                if (mapping.styleFor(binSeconds) != Style::minMax)
                    continue;
                // The column holding the click spans it on both channels; no other column reaches
                // as high (neighbours only get the line's slope).
                int loudest = -1;
                float loudestHigh = 0.0f;
                for (int x = 0; x < 2500; ++x)
                {
                    const auto span =
                        mapping.columnSpan(left.data(), right.data(), bufferStart, static_cast<int>(left.size()), x);
                    expect(span.has_value());
                    if (span.has_value() && span->high > loudestHigh)
                    {
                        loudestHigh = span->high;
                        loudest = x;
                    }
                    if (x == static_cast<int>(column) && span.has_value())
                    {
                        expectEquals(span->high, 0.9f);
                        expectEquals(span->low, -0.5f);
                    }
                }
                expectEquals(static_cast<juce::int64>(loudest), column);
            }
        }

        beginTest("Columns hold every sample exactly once, consistent with sampleToX");
        {
            for (const auto seconds : {4.0, 0.123, 0.0417})
            {
                const auto mapping = mappingFor(layoutShowing(seconds));
                auto previousEnd = mapping.firstSampleAt(0.0);
                for (int x = 0; x < 2500; ++x)
                {
                    const auto first = mapping.firstSampleAt(x);
                    const auto end = mapping.firstSampleAt(x + 1);
                    expectEquals(first, previousEnd);
                    previousEnd = end;
                    if (end > first)
                    {
                        expectEquals(mapping.columnOf(first), static_cast<juce::int64>(x));
                        expectEquals(mapping.columnOf(end - 1), static_cast<juce::int64>(x));
                    }
                }
            }
        }

        beginTest("A column outside the rendered audio has no span");
        {
            const auto mapping = mappingFor(layoutShowing(0.5));
            std::vector<float> samples(100, 0.0f);
            expect(!mapping.columnSpan(samples.data(), samples.data(), 0, 100, 10).has_value());
        }

        beginTest("Band colours are interpolated between bin centres, never moved");
        {
            dsp::analysis::BandWaveform bands;
            bands.binSeconds = 0.01;
            bands.bins.resize(3);
            bands.bins[0].low = 1.0f;
            bands.bins[1].low = 0.0f;
            bands.bins[1].high = 1.0f;
            bands.bins[2].low = 1.0f;
            expectWithinAbsoluteError(OverviewSampleMapping::bandsAt(bands, 0.005).low, 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(OverviewSampleMapping::bandsAt(bands, 0.010).low, 0.5f, 1.0e-6f);
            expectWithinAbsoluteError(OverviewSampleMapping::bandsAt(bands, 0.015).high, 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(OverviewSampleMapping::bandsAt(bands, 0.001).low, 1.0f, 1.0e-6f);
            expectEquals(OverviewSampleMapping::bandsAt(bands, 0.05).low, 0.0f);
            expectEquals(OverviewSampleMapping::bandsAt(bands, -0.001).low, 0.0f);
        }
    }
};

static OverviewSampleMappingTests overviewSampleMappingTests;

} // namespace gedit::ui
