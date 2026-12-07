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

#include "UI/Mixer/MeterScale.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <limits>

namespace gedit::ui
{

class MeterScaleTests : public juce::UnitTest
{
public:
    MeterScaleTests() : juce::UnitTest("MeterScale", "GEdit") {}

    void runTest() override
    {
        constexpr auto inf = std::numeric_limits<double>::infinity();

        beginTest("The dB law matches the fader's range exactly");
        {
            const auto range = MeterScale::faderRange();
            for (double db = MeterScale::minDb; db <= MeterScale::maxDb; db += 0.5)
                expectWithinAbsoluteError(MeterScale::toProportion(db), range.convertTo0to1(db), 1.0e-12);

            // And it is the law the strips used before: setRange + setSkewFactorFromMidPoint(-15).
            juce::Slider slider(juce::Slider::LinearVertical, juce::Slider::NoTextBox);
            slider.setRange(MeterScale::minDb, MeterScale::maxDb, 0.1);
            slider.setSkewFactorFromMidPoint(-15.0);
            for (const auto db : {-70.0, -60.0, -48.0, -24.0, -15.0, -6.0, 0.0, 6.0})
                expectWithinAbsoluteError(MeterScale::toProportion(db), slider.valueToProportionOfLength(db), 1.0e-12);

            juce::Slider styled(juce::Slider::LinearVertical, juce::Slider::NoTextBox);
            styled.setNormalisableRange(MeterScale::faderRange());
            expectWithinAbsoluteError(styled.valueToProportionOfLength(-12.0), MeterScale::toProportion(-12.0),
                                      1.0e-12);
        }

        beginTest("Key positions: ends, the -15 dB midpoint and order");
        {
            expectEquals(MeterScale::toProportion(MeterScale::maxDb), 1.0);
            expectEquals(MeterScale::toProportion(20.0), 1.0);
            expectEquals(MeterScale::toProportion(MeterScale::minDb), 0.0);
            expectEquals(MeterScale::toProportion(-inf), 0.0);
            expectEquals(MeterScale::toProportion(-200.0), 0.0);
            expectWithinAbsoluteError(MeterScale::toProportion(-15.0), 0.5, 1.0e-12);
            expect(MeterScale::toProportion(0.0) > 0.8 && MeterScale::toProportion(0.0) < 0.85);

            for (size_t i = 1; i < MeterScale::markDbs.size(); ++i)
                expect(MeterScale::toProportion(MeterScale::markDbs[i]) <
                       MeterScale::toProportion(MeterScale::markDbs[i - 1]));
        }

        beginTest("Gain to dB and clipping");
        {
            expectEquals(MeterScale::gainToDb(1.0f), 0.0);
            expectWithinAbsoluteError(MeterScale::gainToDb(0.5f), -6.0206, 1.0e-4);
            expect(std::isinf(MeterScale::gainToDb(0.0f)) && MeterScale::gainToDb(0.0f) < 0.0);
            expect(!MeterScale::isClip(1.0f));
            expect(MeterScale::isClip(1.0001f));
        }

        beginTest("Peak readout text");
        {
            expectEquals(MeterScale::formatPeak(-3.21), juce::String("-3.2"));
            expectEquals(MeterScale::formatPeak(-0.04), juce::String("0.0"));
            expectEquals(MeterScale::formatPeak(0.0), juce::String("0.0"));
            expectEquals(MeterScale::formatPeak(0.46), juce::String("+0.5"));
            expectEquals(MeterScale::formatPeak(-23.45), juce::String("-23.5"));
            expectEquals(MeterScale::formatPeak(-99.9), juce::String("-99.9"));
            expectEquals(MeterScale::formatPeak(-100.0), juce::String("-inf"));
            expectEquals(MeterScale::formatPeak(-inf), juce::String("-inf"));
        }

        beginTest("Mark labels");
        {
            expectEquals(MeterScale::markLabel(6.0), juce::String("+6"));
            expectEquals(MeterScale::markLabel(0.0), juce::String("0"));
            expectEquals(MeterScale::markLabel(-48.0), juce::String("-48"));
            expectEquals(MeterScale::markLabel(-inf), juce::String("-inf"));
        }

        beginTest("Marks sit where the fader puts their values");
        {
            const auto marks = MeterScale::layoutMarks(10.0f, 410.0f, 10.0f);
            for (const auto& m : marks)
                expectWithinAbsoluteError(m.y, 410.0f - 400.0f * static_cast<float>(MeterScale::toProportion(m.db)),
                                          1.0e-3f);
            expectEquals(marks.front().y, 10.0f); // +6 at the top
            expectEquals(marks.back().y, 410.0f); // -inf at the bottom
            expect(std::isinf(marks.back().db));
        }

        beginTest("Tall scale: every label and tick fits");
        {
            const auto marks = MeterScale::layoutMarks(0.0f, 1000.0f, 10.0f);
            for (size_t i = 0; i + 1 < marks.size(); ++i)
                expect(marks[i].showLabel && marks[i].showTick, MeterScale::markLabel(marks[i].db));
            expect(marks.back().showLabel);
            // -60 is 1.3% of the way up: 13 px here, enough for both.
            expect(marks[8].y > 980.0f);
        }

        beginTest("Short scale: labels never overlap, and 0 dB and the ends always show");
        {
            for (const auto height : {30.0f, 46.0f, 60.0f, 90.0f, 140.0f, 220.0f})
            {
                const auto labelHeight = 10.0f;
                const auto marks = MeterScale::layoutMarks(5.0f, 5.0f + height, labelHeight);
                expect(marks[1].showLabel, "0 dB");
                expect(marks[9].showLabel, "-inf");
                expect(marks[0].showLabel == (marks[1].y - marks[0].y >= labelHeight), "+6");

                for (size_t a = 0; a < marks.size(); ++a)
                    for (size_t b = a + 1; b < marks.size(); ++b)
                    {
                        if (marks[a].showLabel && marks[b].showLabel)
                            expect(std::abs(marks[a].y - marks[b].y) >= labelHeight);
                        if (marks[a].showTick && marks[b].showTick)
                            expect(std::abs(marks[a].y - marks[b].y) >= 3.0f);
                    }
            }

            // At 46 px (the strips' minimum) -60 is under a pixel above -inf: its label and tick go.
            const auto marks = MeterScale::layoutMarks(0.0f, 46.0f, 10.0f);
            expect(!marks[8].showLabel);
            expect(!marks[8].showTick);
        }

        beginTest("Peak hold: holds for 1.5 s, then falls to the level");
        {
            MeterScale::PeakHold hold;
            hold.update(-6.0, 0.0);
            expectEquals(hold.db, -6.0);
            hold.update(-30.0, 1000.0);
            expectEquals(hold.db, -6.0); // still holding
            hold.update(-30.0, 1500.0);
            expectEquals(hold.db, -6.0); // hold ends at 1.5 s
            hold.update(-30.0, 2000.0);
            expectWithinAbsoluteError(hold.db, -6.0 - MeterScale::PeakHold::fallDbPerSecond * 0.5, 1.0e-9);
            hold.update(-30.0, 10000.0);
            expectEquals(hold.db, -30.0); // stops at the level

            hold.update(-3.0, 10010.0); // a new peak jumps straight up
            expectEquals(hold.db, -3.0);
            hold.update(-3.5, 11000.0);
            expectEquals(hold.db, -3.0);

            hold.reset();
            expect(std::isinf(hold.db) && hold.db < 0.0);
        }
    }
};

static MeterScaleTests meterScaleTests;

} // namespace gedit::ui
