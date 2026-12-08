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

#include "DSP/Analysis/BeatFollower.h"

#include "DSP/Analysis/BeatTracker.h"
#include "DSP/Analysis/FeatureExtractor.h"
#include "SyntheticTracks.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace gedit::dsp::analysis
{

/** BeatFollower (issue #34): beats that follow a drifting live drummer, and transients. */
class BeatFollowerTests : public juce::UnitTest
{
public:
    BeatFollowerTests() : juce::UnitTest("BeatFollower", "GEdit") {}

    static constexpr double rate = 44100.0;

    /** Kick times of a drummer drifting steadily from `fromBpm` to `toBpm` over `count` beats. */
    static std::vector<double> driftingBeats(int count, double from, double fromBpm, double toBpm)
    {
        std::vector<double> times;
        auto t = from;
        for (int n = 0; n < count; ++n)
        {
            times.push_back(t);
            t += 60.0 / (fromBpm + (toBpm - fromBpm) * n / (count - 1));
        }
        return times;
    }

    /** A kick on each of `beats`, a hat between them and a little noise. */
    static juce::AudioBuffer<float> makeDrums(const std::vector<double>& beats)
    {
        std::vector<float> mono(static_cast<size_t>((beats.back() + 1.0) * rate), 0.0f);
        juce::Random random(7);
        for (size_t n = 0; n < beats.size(); ++n)
        {
            synthetic::addKick(mono, rate, beats[n], n % 4 == 0 ? 0.9f : 0.6f);
            if (n + 1 < beats.size())
                synthetic::addHat(mono, rate, 0.5 * (beats[n] + beats[n + 1]), 0.2f, random);
        }
        for (auto& s : mono)
            s += 0.01f * (random.nextFloat() * 2.0f - 1.0f);
        juce::AudioBuffer<float> buffer(1, static_cast<int>(mono.size()));
        buffer.copyFrom(0, 0, mono.data(), static_cast<int>(mono.size()));
        return buffer;
    }

    /** The distance from `t` to the nearest of `times` (sorted). */
    static double nearest(const std::vector<double>& times, double t)
    {
        const auto at = std::lower_bound(times.begin(), times.end(), t);
        auto best = 1.0e9;
        if (at != times.end())
            best = *at - t;
        if (at != times.begin())
            best = std::abs(best) < std::abs(*(at - 1) - t) ? best : *(at - 1) - t;
        return best;
    }

    void runTest() override
    {
        beginTest("Beats follow a drummer drifting from 118 to 122 BPM");
        {
            const auto kicks = driftingBeats(65, 0.5, 118.0, 122.0);
            const auto features = FeatureExtractor().extract(makeDrums(kicks), rate);
            expect(features.has_value());
            if (!features.has_value())
                return;
            const auto grid = BeatTracker().track(*features, 120.0);
            expect(grid.isValid());
            const auto beats = BeatFollower::followBeats(*features, grid);
            expect(std::is_sorted(beats.begin(), beats.end()));

            // The attack envelope peaks a fixed time into each kick: measure from that offset.
            std::vector<double> offsets;
            for (const auto k : kicks)
                offsets.push_back(nearest(beats, k));
            auto sorted = offsets;
            std::sort(sorted.begin(), sorted.end());
            const auto median = sorted[sorted.size() / 2];
            expectLessThan(std::abs(median), 0.02, "the beats sit on the kicks");

            int off = 0;
            for (const auto o : offsets)
                if (std::abs(o - median) > 0.005)
                    ++off;
            expectEquals(off, 0, "every kick found within 5 ms");

            // A steady grid can't: it drifts away from the drummer.
            double gridWorst = 0.0;
            for (const auto k : kicks)
                gridWorst = std::max(gridWorst, std::abs(nearest(grid.beatTimes, k)));
            expectGreaterThan(gridWorst, 0.02);
        }

        beginTest("Transients mark every hit");
        {
            const auto kicks = driftingBeats(33, 0.5, 120.0, 120.0);
            const auto features = FeatureExtractor().extract(makeDrums(kicks), rate);
            expect(features.has_value());
            if (!features.has_value())
                return;
            const auto transients = BeatFollower::findTransients(*features);
            expect(std::is_sorted(transients.begin(), transients.end()));
            for (size_t n = 0; n < kicks.size(); ++n)
                expectLessThan(std::abs(nearest(transients, kicks[n])), 0.02,
                               "kick " + juce::String(static_cast<int>(n)));
            for (size_t i = 1; i < transients.size(); ++i)
                expectGreaterOrEqual(transients[i] - transients[i - 1], 0.05);
        }

        beginTest("Silence and an invalid grid give nothing");
        {
            juce::AudioBuffer<float> silence(1, static_cast<int>(rate * 3));
            silence.clear();
            const auto features = FeatureExtractor().extract(silence, rate);
            expect(features.has_value());
            if (!features.has_value())
                return;
            expect(BeatFollower::followBeats(*features, BeatGridEstimate{}).empty());
            expect(BeatFollower::findTransients(*features).empty());
        }
    }
};

static BeatFollowerTests beatFollowerTests;

} // namespace gedit::dsp::analysis
