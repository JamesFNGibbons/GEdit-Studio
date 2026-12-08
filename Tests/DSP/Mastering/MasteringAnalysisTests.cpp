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

#include "DSP/Mastering/MasteringAnalysis.h"

#include "MasteringTestSignals.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace gedit::dsp
{

class MasteringAnalysisTests : public juce::UnitTest
{
public:
    MasteringAnalysisTests() : juce::UnitTest("MasteringAnalysis", "GEdit") {}

    void runTest() override
    {
        constexpr double rate = 48000.0;

        beginTest("Band centres follow the ISO 1/3-octave series");
        {
            expectWithinAbsoluteError(MasteringAnalysis::spectrumBandCentre(0), 19.69, 0.1);
            expectWithinAbsoluteError(MasteringAnalysis::spectrumBandCentre(17), 1000.0, 1.0e-9);
            expectWithinAbsoluteError(MasteringAnalysis::spectrumBandCentre(30), 20158.7, 1.0);
        }

        beginTest("A -23 dBFS stereo 1 kHz tone");
        {
            const auto tone =
                masteringtest::sine(2, static_cast<int>(rate * 20.0), 1000.0, std::pow(10.0, -23.0 / 20.0), rate);
            std::vector<float> progress;
            const auto report = MasteringAnalysis::analyse(tone, rate,
                                                           [&progress](float value)
                                                           {
                                                               progress.push_back(value);
                                                               return true;
                                                           });
            expect(report.completed);
            expectWithinAbsoluteError(report.durationSeconds, 20.0, 1.0e-9);
            expectWithinAbsoluteError(static_cast<double>(report.integratedLufs), -23.0, 0.1);
            expectWithinAbsoluteError(static_cast<double>(report.maxShortTermLufs), -23.0, 0.1);
            expectWithinAbsoluteError(static_cast<double>(report.loudnessRange), 0.0, 0.5);
            expectWithinAbsoluteError(static_cast<double>(report.truePeakDb), -23.0, 0.3);
            expectWithinAbsoluteError(static_cast<double>(report.crestFactorDb), 3.01, 0.1);
            expectWithinAbsoluteError(static_cast<double>(report.plrDb), 0.0, 0.3);
            expectWithinAbsoluteError(static_cast<double>(report.correlation), 1.0, 1.0e-4);
            expectWithinAbsoluteError(static_cast<double>(report.width), 0.0, 1.0e-6);
            expectWithinAbsoluteError(static_cast<double>(report.lowEndCorrelation), 1.0, 1.0e-3);
            expectEquals(report.clipCount, 0);

            // The tone's band holds its power (-23 dB peak is -26 dB RMS); bands far away hold almost nothing.
            expectWithinAbsoluteError(static_cast<double>(report.spectrumDb[17]), -26.0, 0.5);
            expect(report.spectrumDb[8] < -80.0f);
            expect(report.spectrumDb[28] < -80.0f);

            expect(!progress.empty());
            expect(std::is_sorted(progress.begin(), progress.end()));
            expectWithinAbsoluteError(progress.back(), 1.0f, 0.0f);
        }

        beginTest("Stereo image: uncorrelated, mono and out-of-phase bass");
        {
            const auto noise = masteringtest::noise(2, static_cast<int>(rate * 5.0), 0.5f);
            const auto wide = MasteringAnalysis::analyse(noise, rate, {});
            expectWithinAbsoluteError(static_cast<double>(wide.correlation), 0.0, 0.05);
            expectWithinAbsoluteError(static_cast<double>(wide.width), 0.5, 0.05);

            auto bass = masteringtest::sine(2, static_cast<int>(rate * 5.0), 60.0, 0.5, rate);
            bass.applyGain(1, 0, bass.getNumSamples(), -1.0f);
            const auto inverted = MasteringAnalysis::analyse(bass, rate, {});
            expectWithinAbsoluteError(static_cast<double>(inverted.correlation), -1.0, 1.0e-4);
            expectWithinAbsoluteError(static_cast<double>(inverted.lowEndCorrelation), -1.0, 1.0e-3);
            expectWithinAbsoluteError(static_cast<double>(inverted.width), 1.0, 1.0e-6);
        }

        beginTest("Clipped runs are counted once each");
        {
            auto clipped = masteringtest::sine(2, 48000, 100.0, 1.2, rate);
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < clipped.getNumSamples(); ++i)
                    clipped.setSample(channel, i, std::clamp(clipped.getSample(channel, i), -1.0f, 1.0f));
            const auto report = MasteringAnalysis::analyse(clipped, rate, {});
            expectEquals(report.clipCount, 2 * 200); // one run per half cycle per channel
            expectWithinAbsoluteError(static_cast<double>(report.samplePeakDb), 0.0, 1.0e-6);
        }

        beginTest("Cancelling stops early; results are deterministic");
        {
            const auto noise = masteringtest::noise(2, static_cast<int>(rate * 10.0), 0.5f);
            int calls = 0;
            const auto cancelled = MasteringAnalysis::analyse(noise, rate,
                                                              [&calls](float)
                                                              {
                                                                  ++calls;
                                                                  return calls < 3;
                                                              });
            expect(!cancelled.completed);
            expectEquals(calls, 3);

            const auto first = MasteringAnalysis::analyse(noise, rate, {});
            const auto second = MasteringAnalysis::analyse(noise, rate, {});
            expect(first.completed && second.completed);
            expect(std::memcmp(first.spectrumDb.data(), second.spectrumDb.data(), sizeof(float) * 31) == 0);
            expect(std::memcmp(&first.integratedLufs, &second.integratedLufs, sizeof(float)) == 0);
            expect(std::memcmp(&first.loudnessRange, &second.loudnessRange, sizeof(float)) == 0);
            expect(std::memcmp(&first.truePeakDb, &second.truePeakDb, sizeof(float)) == 0);
        }

        beginTest("Silence and empty input");
        {
            juce::AudioBuffer<float> silence(2, 48000);
            silence.clear();
            const auto report = MasteringAnalysis::analyse(silence, rate, {});
            expect(report.completed);
            expectWithinAbsoluteError(report.integratedLufs, -100.0f, 0.0f);
            expectWithinAbsoluteError(report.plrDb, 0.0f, 0.0f);
            expectWithinAbsoluteError(report.spectrumDb[17], -100.0f, 0.0f);

            const auto empty = MasteringAnalysis::analyse(juce::AudioBuffer<float>(), rate, {});
            expect(empty.completed);
        }
    }
};

static MasteringAnalysisTests masteringAnalysisTests;

} // namespace gedit::dsp
