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

#include "DSP/Restoration/Declicker.h"

#include "DSP/Restoration/ArModel.h"
#include "DSP/Restoration/Restoration.h"
#include "RestorationTestSignals.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace gedit::dsp
{

class DeclickerTests : public juce::UnitTest
{
public:
    DeclickerTests() : juce::UnitTest("Declicker", "GEdit") {}

    void runTest() override
    {
        using namespace restorationtests;

        beginTest("LSAR interpolation rebuilds a gap in a tonal signal");
        {
            juce::AudioBuffer<float> clean(1, 4096);
            clean.clear();
            addSine(clean, 440.0, 0.5);
            addSine(clean, 1310.0, 0.2);
            juce::AudioBuffer<float> damaged(clean);
            auto* x = damaged.getWritePointer(0);
            for (int i = 2000; i < 2030; ++i)
                x[i] = 0.9f;
            expect(ArModel::repairGap(x, 4096, 2000, 2030, 40, 1024));
            const auto error = errorEnergy(clean, damaged, 0, 2000, 30);
            const auto signal = energyOf(clean, 0, 2000, 30);
            expectGreaterThan(toDb(signal / error), 30.0);
        }

        beginTest("Finds at least 95% of injected clicks and improves the SNR by 15 dB or more");
        {
            const int length = static_cast<int>(6.0 * testRate);
            const auto clean = makeMusicLike(1, length, 0.001, 7);
            juce::AudioBuffer<float> clicked(clean);
            auto* x = clicked.getWritePointer(0);

            juce::Random random(42);
            std::vector<std::pair<int, int>> injected;
            const int numClicks = 60;
            const int spacing = (length - static_cast<int>(0.4 * testRate)) / numClicks;
            for (int c = 0; c < numClicks; ++c)
            {
                const int start = static_cast<int>(0.2 * testRate) + c * spacing + random.nextInt(spacing / 2);
                const int clickLength = 1 + random.nextInt(40);
                const auto amplitude = 0.3f + 0.3f * random.nextFloat();
                const auto sign = random.nextBool() ? 1.0f : -1.0f;
                for (int i = 0; i < clickLength; ++i)
                {
                    const auto decay = std::exp(-3.0f * static_cast<float>(i) / static_cast<float>(clickLength));
                    x[start + i] += sign * amplitude * decay * ((i % 2) == 0 ? 1.0f : -0.6f);
                }
                injected.emplace_back(start, start + clickLength);
            }

            RestorationSettings settings;
            settings.declick.enabled = true;
            settings.declick.strength = 0.6f;
            juce::AudioBuffer<float> restored;
            RestorationProcessor::Stats stats;
            expect(render(settings, clicked, restored, 65536, false, &stats).wasOk());

            int found = 0;
            for (const auto& click : injected)
            {
                bool hit = false;
                for (const auto& region : stats.clickRegions)
                    if (region.first < click.second + 4 && click.first - 4 < region.second)
                        hit = true;
                if (hit)
                    ++found;
            }
            logMessage("Clicks found: " + juce::String(found) + " of " + juce::String(numClicks) +
                       ", regions repaired: " + juce::String(static_cast<int>(stats.clickRegions.size())));
            expectGreaterOrEqual(found * 100, numClicks * 95);

            // Diagnostics: where the remaining error is.
            {
                juce::int64 repairedSamples = 0;
                for (const auto& region : stats.clickRegions)
                    repairedSamples += region.second - region.first;
                logMessage("Repaired samples: " + juce::String(repairedSamples) +
                           ", straight-line fallbacks: " + juce::String(stats.clickFallbacks));
                std::vector<unsigned char> repairedMask(static_cast<size_t>(length), 0);
                for (const auto& region : stats.clickRegions)
                    for (auto i = std::max<juce::int64>(0, region.first);
                         i < std::min<juce::int64>(length, region.second); ++i)
                        repairedMask[static_cast<size_t>(i)] = 1;
                std::vector<unsigned char> clickMask(static_cast<size_t>(length), 0);
                for (const auto& click : injected)
                    for (int i = click.first; i < click.second; ++i)
                        clickMask[static_cast<size_t>(i)] = 1;

                const auto* c = clean.getReadPointer(0);
                const auto* d = clicked.getReadPointer(0);
                const auto* r = restored.getReadPointer(0);
                double insideBefore = 0.0, insideAfter = 0.0, outsideBefore = 0.0, outsideAfter = 0.0;
                double missedBefore = 0.0, missedAfter = 0.0;
                int missedSamples = 0;
                for (int i = 0; i < length; ++i)
                {
                    const auto eb = static_cast<double>(d[i]) - static_cast<double>(c[i]);
                    const auto ea = static_cast<double>(r[i]) - static_cast<double>(c[i]);
                    if (repairedMask[static_cast<size_t>(i)] != 0)
                    {
                        insideBefore += eb * eb;
                        insideAfter += ea * ea;
                    }
                    else
                    {
                        outsideBefore += eb * eb;
                        outsideAfter += ea * ea;
                        if (clickMask[static_cast<size_t>(i)] != 0)
                        {
                            missedBefore += eb * eb;
                            missedAfter += ea * ea;
                            ++missedSamples;
                        }
                    }
                }
                logMessage("Error inside repaired regions: before " + juce::String(insideBefore, 5) + ", after " +
                           juce::String(insideAfter, 5) + "; outside: before " + juce::String(outsideBefore, 5) +
                           ", after " + juce::String(outsideAfter, 5));
                logMessage("Click samples outside every region: " + juce::String(missedSamples) + ", error before " +
                           juce::String(missedBefore, 5) + ", after " + juce::String(missedAfter, 5));

                // Theoretical floor: the broadband noise in the repaired samples, which no
                // interpolator can recreate (the tones alone are predictable).
                const auto tonesOnly = makeMusicLike(1, length, 0.0, 7);
                const auto* tones = tonesOnly.getReadPointer(0);
                double noiseFloor = 0.0;
                for (int i = 0; i < length; ++i)
                    if (repairedMask[static_cast<size_t>(i)] != 0)
                    {
                        const auto noise = static_cast<double>(c[i]) - static_cast<double>(tones[i]);
                        noiseFloor += noise * noise;
                    }
                logMessage("Noise energy in the repaired samples (floor): " + juce::String(noiseFloor, 6) +
                           "; error after is " + juce::String(toDb(insideAfter / std::max(1.0e-20, noiseFloor)), 1) +
                           " dB above it");

                for (size_t k = 0; k < 3 && k < injected.size(); ++k)
                {
                    const auto& click = injected[k];
                    juce::String bounds;
                    for (const auto& region : stats.clickRegions)
                        if (region.first < click.second + 64 && click.first - 64 < region.second)
                            bounds << "[" << juce::String(region.first) << ", " << juce::String(region.second) << ") ";
                    double maxBefore = 0.0, maxAfter = 0.0;
                    for (int i = click.first; i < click.second; ++i)
                    {
                        maxBefore =
                            std::max(maxBefore, std::abs(static_cast<double>(d[i]) - static_cast<double>(c[i])));
                        maxAfter = std::max(maxAfter, std::abs(static_cast<double>(r[i]) - static_cast<double>(c[i])));
                    }
                    logMessage("Click " + juce::String(static_cast<int>(k)) + " [" + juce::String(click.first) + ", " +
                               juce::String(click.second) + "): regions " + bounds + "max error before " +
                               juce::String(maxBefore, 4) + ", after " + juce::String(maxAfter, 4));
                }

                // Alignment: the lag (output against clean) with the least error should be 0.
                int bestLag = 0;
                double bestError = -1.0;
                const int from = static_cast<int>(0.5 * testRate);
                const int count = static_cast<int>(testRate);
                for (int lag = -8; lag <= 8; ++lag)
                {
                    double error = 0.0;
                    for (int i = from; i < from + count; ++i)
                    {
                        const auto e = static_cast<double>(r[i + lag]) - static_cast<double>(c[i]);
                        error += e * e;
                    }
                    if (bestError < 0.0 || error < bestError)
                    {
                        bestError = error;
                        bestLag = lag;
                    }
                }
                logMessage("Best output/clean lag: " + juce::String(bestLag));
                expectEquals(bestLag, 0);
            }

            const int start = static_cast<int>(0.1 * testRate);
            const int span = length - 2 * start;
            const auto signal = energyOf(clean, 0, start, span);
            const auto before = toDb(signal / errorEnergy(clean, clicked, 0, start, span));
            const auto after = toDb(signal / errorEnergy(clean, restored, 0, start, span));
            logMessage("SNR before " + juce::String(before, 1) + " dB, after " + juce::String(after, 1) + " dB");
            expectGreaterOrEqual(after - before, 15.0);
        }

        beginTest("Leaves a clean signal essentially untouched");
        {
            const int length = static_cast<int>(2.0 * testRate);
            const auto clean = makeMusicLike(1, length, 0.001, 3);
            RestorationSettings settings;
            settings.declick.enabled = true;
            juce::AudioBuffer<float> restored;
            expect(render(settings, clean, restored).wasOk());
            const auto signal = energyOf(clean, 0, 0, length);
            expectGreaterThan(toDb(signal / std::max(1.0e-20, errorEnergy(clean, restored, 0, 0, length))), 50.0);
        }
    }
};

static DeclickerTests declickerTests;

} // namespace gedit::dsp
