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

#include "DSP/Restoration/Decrackler.h"

#include "DSP/Restoration/ArModel.h"
#include "DSP/Restoration/RestorationMath.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp
{

using restoration::toSize;

namespace
{

double clampStrength(float strength) { return static_cast<double>(juce::jlimit(0.0f, 1.0f, strength)); }

ClickDetectorSettings makeCrackleSettings(float strength, double sampleRate)
{
    using namespace restoration;
    ClickDetectorSettings settings;
    settings.order = std::min(48, scaledFor(16, sampleRate, 8));
    settings.frameSize = scaledFor(512, sampleRate, 128);
    settings.threshold = 6.0 - 3.0 * clampStrength(strength);
    settings.mergeDistance = scaledFor(3, sampleRate, 1);
    settings.padding = 1;
    settings.maxLength = samplesFor(0.001, sampleRate, 4);
    return settings;
}

ClickRepairOptions makeCrackleOptions(bool preserveTransients, double sampleRate)
{
    using namespace restoration;
    ClickRepairOptions options;
    options.passes = 1;
    options.preserveTransients = preserveTransients;
    options.onsetSpan = samplesFor(0.003, sampleRate);
    options.shortGap = samplesFor(0.001, sampleRate, 4);
    options.shortOrderMin = 12;
    options.shortOrderMax = 32;
    options.longOrder = 32;
    options.minContext = scaledFor(256, sampleRate, 128);
    return options;
}

} // namespace

Decrackler::Decrackler(float strength, bool preserveTransients, double sampleRate, int numChannelsToUse)
    : RestorationStage(numChannelsToUse, restoration::samplesFor(0.25, sampleRate),
                       restoration::samplesFor(0.05, sampleRate), restoration::samplesFor(0.05, sampleRate), true),
      detector(makeCrackleSettings(strength, sampleRate)),
      options(makeCrackleOptions(preserveTransients, sampleRate)),
      keepTransients(preserveTransients),
      limitInSigmas(4.5 - 2.0 * clampStrength(strength)),
      limiterOrder(std::min(48, restoration::scaledFor(16, sampleRate, 8))),
      limiterFrame(restoration::scaledFor(512, sampleRate, 128)),
      isolationSpan(restoration::samplesFor(0.002, sampleRate, 8))
{
}

Decrackler::~Decrackler() = default;

void Decrackler::processBlock(float* const* work, float* const* out)
{
    const int history = getHistorySize();
    const int block = getBlockSize();
    const int length = getWorkSize();

    for (int ch = 0; ch < getNumChannels(); ++ch)
    {
        repairedThisBlock.clear();
        numRepaired += detector.detectAndRepair(work[ch], length, history, history + block, options, repairedThisBlock);
        limitExcitation(work[ch], length, history, history + block);
        juce::FloatVectorOperations::copy(out[ch], work[ch] + history, block);
    }
}

void Decrackler::limitExcitation(float* x, int length, int begin, int end)
{
    const int p = limiterOrder;
    const int frame = limiterFrame;
    begin = std::max(begin, p);
    autocorrelation.resize(toSize(p + 1));
    coefficients.resize(toSize(p));
    const auto* a = coefficients.data();

    for (int frameStart = begin; frameStart < end; frameStart += frame)
    {
        const int frameEnd = std::min(frameStart + frame, end);
        const int fitStart = std::max(0, frameStart - frame / 2);
        const int fitEnd = std::min(length, frameEnd + frame / 2);
        std::fill(autocorrelation.begin(), autocorrelation.end(), 0.0);
        ArModel::accumulateAutocorrelation(x + fitStart, fitEnd - fitStart, p, autocorrelation.data());
        if (!ArModel::levinson(autocorrelation.data(), p, coefficients.data()))
            continue;

        const int n = frameEnd - frameStart;
        excitation.resize(toSize(n));
        magnitudes.resize(toSize(n));
        auto* e = excitation.data();
        auto* mag = magnitudes.data();
        for (int i = 0; i < n; ++i)
        {
            const int t = frameStart + i;
            double prediction = 0.0;
            for (int j = 0; j < p; ++j)
                prediction += a[j] * static_cast<double>(x[t - 1 - j]);
            e[i] = static_cast<double>(x[t]) - prediction;
            mag[i] = std::abs(e[i]);
        }

        const auto sigma = 1.4826 * restoration::medianOf(magnitudes);
        if (!(sigma > 1.0e-9))
            continue;
        const auto limit = limitInSigmas * sigma;

        for (int i = 0; i < n; ++i)
        {
            const auto excess = std::abs(e[i]) - limit;
            if (excess <= 0.0)
                continue;

            if (keepTransients)
            {
                // Isolated spikes are crackle; a burst of large excitation is a transient.
                double energy = 0.0;
                int count = 0;
                for (int k = std::max(0, i - isolationSpan); k < std::min(n, i + isolationSpan + 1); ++k)
                {
                    if (std::abs(k - i) <= 2)
                        continue;
                    energy += e[k] * e[k];
                    ++count;
                }
                if (count > 0 && std::sqrt(energy / count) > 2.0 * sigma)
                    continue;
            }

            const int t = frameStart + i;
            x[t] = static_cast<float>(static_cast<double>(x[t]) - std::copysign(excess, e[i]));
            ++numLimited;
        }
    }
}

} // namespace gedit::dsp
