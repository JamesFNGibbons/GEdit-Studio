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

#include "Engine/Mastering/EqResponse.h"
#include "Engine/Mastering/LoudnessNormalisation.h"
#include "Engine/Mastering/MasteringAssistant.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gedit::engine
{

/** The mastering assistant's maths against synthetic analysis reports, the loudness-normalised export
    gain maths and the EQ response curve. */
class MasteringAssistantTests : public juce::UnitTest
{
public:
    MasteringAssistantTests() : juce::UnitTest("Mastering assistant", "GEdit") {}

    /** A report whose spectrum is exactly `style`'s reference tilt plus `offsetDb` per band from
        `extra` (index, dB), with the given loudness and dynamics. */
    static dsp::MasteringAnalysis::Report makeReport(MasteringStyle style, float lufs, float crest, float plr,
                                                     std::vector<std::pair<size_t, float>> extra = {})
    {
        dsp::MasteringAnalysis::Report report{};
        report.integratedLufs = lufs;
        report.loudnessRange = 6.0f;
        report.truePeakDb = lufs + plr;
        report.crestFactorDb = crest;
        report.plrDb = plr;
        report.correlation = 0.5f;
        report.width = 0.5f;
        report.lowEndCorrelation = 0.95f;
        report.clipCount = 0;
        const auto tilt = MasteringAssistant::getReferenceTilt(style);
        std::copy_n(tilt.begin(), std::min(tilt.size(), report.spectrumDb.size()), report.spectrumDb.begin());
        for (auto& v : report.spectrumDb)
            v -= 20.0f; // levels don't matter, only the shape
        for (const auto& [index, db] : extra)
            report.spectrumDb[index] += db;
        return report;
    }

    const MasteringPlan::EqMove* findMove(const MasteringPlan& plan, const char* label)
    {
        for (const auto& move : plan.eq)
            if (juce::String(move.label) == label)
                return &move;
        return nullptr;
    }

    void runTest() override
    {
        beginTest("A mix already on the reference tilt gets no EQ");
        {
            const auto plan = MasteringAssistant::suggest(makeReport(MasteringStyle::streaming, -14.0f, 10.0f, 9.0f),
                                                          MasteringStyle::streaming, {-14.0f, -1.0f});
            expect(plan.eq.empty());
            expectWithinAbsoluteError(plan.limiterGainDb, 0.0f, 1.0e-5f);
        }

        beginTest("Dull highs are lifted gently, never more than 3 dB");
        {
            // 8, 10, 12.5 and 16 kHz (bands 26..29) 4 dB down: half way back is +2 dB of air.
            const auto plan =
                MasteringAssistant::suggest(makeReport(MasteringStyle::streaming, -16.0f, 10.0f, 9.0f,
                                                       {{26, -4.0f}, {27, -4.0f}, {28, -4.0f}, {29, -4.0f}}),
                                            MasteringStyle::streaming, {-14.0f, -1.0f});
            const auto* air = findMove(plan, "air");
            expect(air != nullptr);
            if (air != nullptr)
            {
                expect(air->shape == MasteringPlan::BandShape::highShelf);
                expect(air->gainDb > 1.0f && air->gainDb <= MasteringAssistant::maxEqDb);
            }

            // Far too dull: still capped at 3 dB.
            const auto extreme =
                MasteringAssistant::suggest(makeReport(MasteringStyle::streaming, -16.0f, 10.0f, 9.0f,
                                                       {{26, -30.0f}, {27, -30.0f}, {28, -30.0f}, {29, -30.0f}}),
                                            MasteringStyle::streaming, {-14.0f, -1.0f});
            for (const auto& move : extreme.eq)
                expect(std::abs(move.gainDb) <= MasteringAssistant::maxEqDb);
            const auto* cappedAir = findMove(extreme, "air");
            expect(cappedAir != nullptr && juce::approximatelyEqual(cappedAir->gainDb, MasteringAssistant::maxEqDb));
        }

        beginTest("A muddy low-mid is cut");
        {
            const auto plan = MasteringAssistant::suggest(makeReport(MasteringStyle::streaming, -14.0f, 10.0f, 9.0f,
                                                                     {{10, 5.0f}, {11, 5.0f}, {12, 5.0f}, {13, 5.0f}}),
                                                          MasteringStyle::streaming, {-14.0f, -1.0f});
            const auto* mud = findMove(plan, "mud");
            expect(mud != nullptr && mud->gainDb < 0.0f);
        }

        beginTest("Dynamics: compression from crest factor and PLR, none for Preserve Dynamics");
        {
            const auto dynamic = makeReport(MasteringStyle::loudAndPunchy, -18.0f, 16.0f, 16.0f);
            const auto punchy = MasteringAssistant::suggest(dynamic, MasteringStyle::loudAndPunchy, {-9.0f, -1.0f});
            expect(punchy.compressor);
            expect(punchy.compRatio > 2.5f);
            expect(punchy.multiband);

            const auto squashed = makeReport(MasteringStyle::streaming, -9.0f, 7.0f, 7.0f);
            expect(!MasteringAssistant::suggest(squashed, MasteringStyle::streaming, {-14.0f, -1.0f}).compressor);

            const auto preserved =
                MasteringAssistant::suggest(dynamic, MasteringStyle::preserveDynamics, {-14.0f, -1.0f});
            expect(!preserved.compressor && !preserved.multiband && !preserved.saturation);
            expect(preserved.eq.empty());
        }

        beginTest("Low end: Club is always mono below 120 Hz; others only when the bass is wide");
        {
            auto report = makeReport(MasteringStyle::club, -12.0f, 10.0f, 10.0f);
            expectWithinAbsoluteError(
                MasteringAssistant::suggest(report, MasteringStyle::club, {-8.0f, -1.0f}).bassMonoHz, 120.0f, 1.0e-5f);
            expectWithinAbsoluteError(
                MasteringAssistant::suggest(report, MasteringStyle::streaming, {-14.0f, -1.0f}).bassMonoHz, 0.0f,
                1.0e-5f);
            report.lowEndCorrelation = 0.2f;
            expect(MasteringAssistant::suggest(report, MasteringStyle::streaming, {-14.0f, -1.0f}).bassMonoHz > 0.0f);
        }

        beginTest("The limiter gain aims at the target and converges over passes");
        {
            const auto plan = MasteringAssistant::suggest(makeReport(MasteringStyle::club, -16.0f, 10.0f, 9.0f),
                                                          MasteringStyle::club, {-8.0f, -1.0f});
            expectWithinAbsoluteError(plan.limiterGainDb, 8.0f, 1.0e-5f);
            expectWithinAbsoluteError(plan.limiterCeilingDb, -1.0f, 1.0e-5f);

            // A limiter that loses 30% of the extra gain: three passes get within the tolerance.
            const auto measuredWith = [](float gain) { return -16.0f + gain * 0.7f; };
            float gain = plan.limiterGainDb;
            for (int pass = 0; pass < 3 && !MasteringAssistant::isOnTarget(measuredWith(gain), -8.0f); ++pass)
                gain = MasteringAssistant::nextLimiterGain(gain, measuredWith(gain), -8.0f);
            expect(MasteringAssistant::isOnTarget(measuredWith(gain), -8.0f));

            // Silence doesn't move it.
            expectWithinAbsoluteError(MasteringAssistant::nextLimiterGain(3.0f, -100.0f, -8.0f), 3.0f, 1.0e-5f);
        }

        beginTest("The summary says what was done in plain English");
        {
            const auto plan =
                MasteringAssistant::suggest(makeReport(MasteringStyle::streaming, -16.0f, 10.0f, 9.0f,
                                                       {{26, -3.0f}, {27, -3.0f}, {28, -3.0f}, {29, -3.0f}}),
                                            MasteringStyle::streaming, {-14.0f, -1.0f});
            const auto summary =
                MasteringAssistant::summarise(plan, {-14.0f, -1.0f}, -14.1f, -1.2f).joinIntoString("\n");
            expect(summary.contains("Lifted 10 kHz air by"));
            expect(summary.contains("Set the limiter to reach"));
            expect(summary.contains("14.0 LUFS"));
            expect(summary.contains("dBTP"));
        }

        beginTest("Loudness-normalised export: gain to the target, limiter only past the ceiling");
        {
            auto plan = LoudnessNormalisation::plan(-20.0f, -6.0f, -14.0f, -1.0f);
            expectWithinAbsoluteError(plan.gainDb, 6.0f, 1.0e-5f);
            expect(plan.needsLimiter); // the peak would land at 0 dBTP, over the -1 dBTP ceiling
            expectWithinAbsoluteError(plan.expectedTruePeakDb, 0.0f, 1.0e-5f);

            plan = LoudnessNormalisation::plan(-20.0f, -8.0f, -14.0f, -1.0f);
            expect(!plan.needsLimiter); // -2 dBTP after the gain: under the ceiling

            plan = LoudnessNormalisation::plan(-10.0f, -0.5f, -14.0f, -1.0f);
            expectWithinAbsoluteError(plan.gainDb, -4.0f, 1.0e-5f); // turned down: never needs a limiter
            expect(!plan.needsLimiter);

            plan = LoudnessNormalisation::plan(-100.0f, -100.0f, -14.0f, -1.0f);
            expectWithinAbsoluteError(plan.gainDb, 0.0f, 1.0e-5f); // silence stays silent
            expect(!plan.needsLimiter);

            plan = LoudnessNormalisation::plan(-60.0f, -40.0f, -8.0f, -1.0f);
            expectWithinAbsoluteError(plan.gainDb, LoudnessNormalisation::maxGainDb, 1.0e-5f);

            expectWithinAbsoluteError(LoudnessNormalisation::safetyTrimDb(0.4f, -1.0f), -1.4f, 1.0e-5f);
            expectWithinAbsoluteError(LoudnessNormalisation::safetyTrimDb(-3.0f, -1.0f), 0.0f, 1.0e-5f);
        }

        beginTest("EQ response: flat at 0 dB, the gain at a peak's centre, shelves at their ends");
        {
            using namespace mastering;
            EqBand peak{EqShape::peak, 1000.0f, 4.0f, 1.0f, true};
            expectWithinAbsoluteError(bandResponseDb(peak, 1000.0, 48000.0), 4.0f, 0.05f);
            expectWithinAbsoluteError(bandResponseDb(peak, 20.0, 48000.0), 0.0f, 0.1f);

            EqBand flat{EqShape::peak, 1000.0f, 0.0f, 1.0f, true};
            expectWithinAbsoluteError(bandResponseDb(flat, 3000.0, 48000.0), 0.0f, 1.0e-4f);

            EqBand shelf{EqShape::highShelf, 8000.0f, 3.0f, 0.7f, true};
            expectWithinAbsoluteError(bandResponseDb(shelf, 20000.0, 48000.0), 3.0f, 0.3f);
            expectWithinAbsoluteError(bandResponseDb(shelf, 100.0, 48000.0), 0.0f, 0.05f);

            EqBand off = peak;
            off.enabled = false;
            expectWithinAbsoluteError(eqResponseDb({peak, off}, 1000.0), 4.0f, 0.05f);

            expect(eqShapeFromText("Low Shelf") == EqShape::lowShelf);
            expect(eqShapeFromText("High Cut") == EqShape::highCut);
            expect(eqShapeFromText("Bell") == EqShape::peak);
        }
    }
};

static MasteringAssistantTests masteringAssistantTests;

} // namespace gedit::engine
