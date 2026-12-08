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

#include "DSP/Restoration/RestorationMath.h"

#include <algorithm>

namespace gedit::dsp
{

namespace
{

ClickDetectorSettings makeDetectorSettings(float strength, double sampleRate)
{
    using namespace restoration;
    const auto s = static_cast<double>(juce::jlimit(0.0f, 1.0f, strength));
    ClickDetectorSettings settings;
    settings.order = std::min(64, scaledFor(24, sampleRate, 12));
    settings.frameSize = scaledFor(1024, sampleRate, 256);
    settings.threshold = 9.0 - 5.0 * s;
    settings.mergeDistance = samplesFor(0.001, sampleRate);
    settings.padding = 1 + scaledFor(1, sampleRate);
    settings.maxLength = samplesFor(0.020, sampleRate);
    settings.extendSingleSided = true;
    settings.robustFit = true;
    return settings;
}

ClickRepairOptions makeRepairOptions(bool preserveTransients, double sampleRate)
{
    using namespace restoration;
    ClickRepairOptions options;
    options.passes = 2;
    options.preserveTransients = preserveTransients;
    options.onsetSpan = samplesFor(0.005, sampleRate);
    options.shortGap = samplesFor(0.003, sampleRate);
    options.shortOrderMin = 16;
    options.shortOrderMax = 64;
    options.longOrder = std::min(160, scaledFor(100, sampleRate, 40));
    options.minContext = scaledFor(512, sampleRate, 256);
    return options;
}

} // namespace

Declicker::Declicker(float strength, bool preserveTransients, double sampleRate, int numChannelsToUse)
    : RestorationStage(numChannelsToUse, restoration::samplesFor(0.25, sampleRate),
                       restoration::samplesFor(0.1, sampleRate), restoration::samplesFor(0.1, sampleRate), true),
      detector(makeDetectorSettings(strength, sampleRate)),
      options(makeRepairOptions(preserveTransients, sampleRate))
{
}

Declicker::~Declicker() = default;

void Declicker::processBlock(float* const* work, float* const* out)
{
    const int history = getHistorySize();
    const int block = getBlockSize();
    const int length = getWorkSize();
    const auto blockStart = getBlockStart();

    for (int ch = 0; ch < getNumChannels(); ++ch)
    {
        repairedThisBlock.clear();
        numRepaired += detector.detectAndRepair(work[ch], length, history, history + block, options, repairedThisBlock);

        for (const auto& region : repairedThisBlock)
            if (repairedRegions.size() < maxStoredRegions)
                repairedRegions.emplace_back(blockStart + (region.start - history),
                                             blockStart + (region.end - history));

        juce::FloatVectorOperations::copy(out[ch], work[ch] + history, block);
    }
}

} // namespace gedit::dsp
