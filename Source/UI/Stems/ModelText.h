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

#pragma once

#include "AI/Stems.h"

#include <juce_core/juce_core.h>

#include <vector>

namespace gedit::ui
{

/** Words for the stems setup wizard and Settings > Models. Plain functions: any thread. */

/** A size as people read it on a Mac (decimal units): "980 KB", "610 MB", "1.4 GB". */
inline juce::String formatByteSize(juce::int64 bytes)
{
    constexpr double kb = 1000.0, mb = kb * 1000.0, gb = mb * 1000.0;
    const auto b = static_cast<double>(juce::jmax(juce::int64{0}, bytes));
    if (b < kb)
        return juce::String(static_cast<int>(b)) + " bytes";
    if (b < mb)
        return juce::String(juce::roundToInt(b / kb)) + " KB";
    if (b < gb)
        return juce::String(juce::roundToInt(b / mb)) + " MB";
    return (b < 10.0 * gb ? juce::String(b / gb, 1) : juce::String(juce::roundToInt(b / gb))) + " GB";
}

/** "Fast", "Balanced" or "Ultra". */
inline juce::String getQualityName(ai::StemQuality quality)
{
    switch (quality)
    {
        case ai::StemQuality::fast: return "Fast";
        case ai::StemQuality::balanced: return "Balanced";
        case ai::StemQuality::ultra: return "Ultra";
    }
    return "Ultra";
}

/** What the quality gives, in a few plain words (the wizard's cards and the Stems panel's hint). */
inline juce::String getQualityDescription(ai::StemQuality quality)
{
    switch (quality)
    {
        case ai::StemQuality::fast: return "Quick 4-stem split, ready in seconds";
        case ai::StemQuality::balanced: return "Cleaner drums and vocals";
        case ai::StemQuality::ultra: return "Cleanest separation, several models combined";
    }
    return {};
}

/** The total download size of `models`. */
inline juce::int64 getTotalSize(const std::vector<ai::ModelInfo>& models)
{
    juce::int64 total = 0;
    for (const auto& model : models)
        total += juce::jmax(juce::int64{0}, model.sizeBytes);
    return total;
}

} // namespace gedit::ui
