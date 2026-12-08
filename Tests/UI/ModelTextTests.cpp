/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "UI/Stems/ModelText.h"

#include <juce_core/juce_core.h>

namespace gedit::ui
{

class ModelTextTests : public juce::UnitTest
{
public:
    ModelTextTests() : juce::UnitTest("ModelText", "GEdit") {}

    void runTest() override
    {
        beginTest("Sizes read like Finder's");
        {
            expectEquals(formatByteSize(0), juce::String("0 bytes"));
            expectEquals(formatByteSize(999), juce::String("999 bytes"));
            expectEquals(formatByteSize(47'400), juce::String("47 KB"));
            expectEquals(formatByteSize(610'000'000), juce::String("610 MB"));
            expectEquals(formatByteSize(1'268'000'000), juce::String("1.3 GB"));
            expectEquals(formatByteSize(24'000'000'000), juce::String("24 GB"));
            expectEquals(formatByteSize(-5), juce::String("0 bytes"));
        }

        beginTest("Quality names and total sizes");
        {
            expectEquals(getQualityName(ai::StemQuality::ultra), juce::String("Ultra"));
            expectEquals(getQualityName(ai::StemQuality::fast), juce::String("Fast"));
            expectEquals(getQualityName(ai::StemQuality::balanced), juce::String("Balanced"));
            expectEquals(getQualityDescription(ai::StemQuality::fast),
                         juce::String("Quick 4-stem split, ready in seconds"));
            expectEquals(getQualityDescription(ai::StemQuality::balanced), juce::String("Cleaner drums and vocals"));
            expectEquals(getQualityDescription(ai::StemQuality::ultra),
                         juce::String("Cleanest separation, several models combined"));
            std::vector<ai::ModelInfo> models(2);
            models[0].sizeBytes = 100;
            models[1].sizeBytes = 250;
            expectEquals(getTotalSize(models), juce::int64{350});
        }
    }
};

static ModelTextTests modelTextTests;

} // namespace gedit::ui
