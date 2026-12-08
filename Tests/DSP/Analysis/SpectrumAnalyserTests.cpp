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

#include "DSP/Analysis/SpectrumAnalyser.h"

#include <cmath>
#include <numbers>
#include <vector>

namespace gedit::dsp::analysis
{

class SpectrumAnalyserTests : public juce::UnitTest
{
public:
    SpectrumAnalyserTests() : juce::UnitTest("SpectrumAnalyser", "GEdit") {}

    void runTest() override
    {
        constexpr double rate = 48000.0;
        constexpr int n = SpectrumAnalyser::fftSize;

        beginTest("A full-scale sine reads 0 dB in its bin and far less elsewhere");
        {
            SpectrumAnalyser analyser;
            analyser.setSampleRate(rate);
            analyser.setBallistics({0.0f, 30.0f}); // no smoothing: the levels are the measurement
            constexpr int bin = 100;
            const auto hz = analyser.getBinFrequency(bin);
            expectWithinAbsoluteError(hz, bin * rate / n, 1.0e-9);

            std::vector<float> sine(static_cast<size_t>(n));
            for (size_t i = 0; i < sine.size(); ++i)
                sine[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate));
            analyser.process(sine.data(), 1.0 / 30.0);

            expectWithinAbsoluteError(analyser.getBinDb(bin), 0.0f, 0.1f);
            expect(analyser.getBinDb(bin + 20) < -60.0f);
            expect(analyser.getBinDb(10) < -60.0f);
            // A pixel column spanning the bin sees its peak.
            expectWithinAbsoluteError(analyser.getLevelDb(hz * 0.97, hz * 1.03), 0.0f, 0.1f);
        }

        beginTest("Silence reads the floor");
        {
            SpectrumAnalyser analyser;
            std::vector<float> silence(static_cast<size_t>(n), 0.0f);
            analyser.setBallistics({0.0f, 30.0f});
            analyser.process(silence.data(), 0.1);
            expectEquals(analyser.getBinDb(50), SpectrumAnalyser::floorDb);
            expectEquals(SpectrumAnalyser::magnitudeToDb(0.0f), SpectrumAnalyser::floorDb);
        }

        beginTest("The tilt pivots at 1 kHz");
        {
            expectWithinAbsoluteError(SpectrumAnalyser::tiltDb(1000.0, 4.5f), 0.0f, 1.0e-5f);
            expectWithinAbsoluteError(SpectrumAnalyser::tiltDb(2000.0, 4.5f), 4.5f, 1.0e-4f);
            expectWithinAbsoluteError(SpectrumAnalyser::tiltDb(250.0, 4.5f), -9.0f, 1.0e-4f);
            expectWithinAbsoluteError(SpectrumAnalyser::tiltDb(0.0, 3.0f), SpectrumAnalyser::tiltDb(10.0, 3.0f),
                                      1.0e-6f);
        }

        beginTest("Levels rise fast and fall slowly");
        {
            const SpectrumAnalyser::Ballistics b{0.01f, 24.0f};
            // Attack: three time constants in one 30 ms frame get most of the way.
            const auto risen = SpectrumAnalyser::smoothLevel(-60.0f, 0.0f, 0.03, b);
            expect(risen > -4.0f && risen < 0.0f);
            // No attack time: straight to the target.
            expectEquals(SpectrumAnalyser::smoothLevel(-60.0f, -6.0f, 0.03, {0.0f, 24.0f}), -6.0f);
            // Decay: a steady 24 dB/s, never below the target.
            expectWithinAbsoluteError(SpectrumAnalyser::smoothLevel(-10.0f, -60.0f, 0.5, b), -22.0f, 1.0e-4f);
            expectEquals(SpectrumAnalyser::smoothLevel(-10.0f, -12.0f, 0.5, b), -12.0f);
            // A stall of the timer doesn't make anything jump further than a second's worth.
            expectWithinAbsoluteError(SpectrumAnalyser::smoothLevel(0.0f, -120.0f, 10.0, b), -24.0f, 1.0e-4f);
        }

        beginTest("Decay without new frames falls towards the floor");
        {
            SpectrumAnalyser analyser;
            analyser.setBallistics({0.0f, 30.0f});
            std::vector<float> sine(static_cast<size_t>(n));
            for (size_t i = 0; i < sine.size(); ++i)
                sine[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * 0.25 * static_cast<double>(i)));
            analyser.process(sine.data(), 0.1);
            const auto before = analyser.getBinDb(n / 4);
            analyser.decay(0.5);
            expectWithinAbsoluteError(analyser.getBinDb(n / 4), before - 15.0f, 1.0e-3f);
            analyser.reset();
            expectEquals(analyser.getBinDb(n / 4), SpectrumAnalyser::floorDb);
        }
    }
};

static SpectrumAnalyserTests spectrumAnalyserTests;

} // namespace gedit::dsp::analysis
