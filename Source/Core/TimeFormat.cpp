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

#include "Core/TimeFormat.h"

#include <cmath>

namespace gedit::core::timeformat
{

namespace
{
constexpr double sixteenthBeats = 0.25;
}

juce::String formatMinSec(double seconds, Precision precision)
{
    const auto clamped = juce::jmax(0.0, seconds);

    if (precision == Precision::wholeSeconds)
    {
        const auto total = static_cast<juce::int64>(std::llround(clamped));
        return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
    }

    const auto totalMs = static_cast<juce::int64>(std::llround(clamped * 1000.0));
    const auto minutes = totalMs / 60000;
    const auto secs = (totalMs / 1000) % 60;
    const auto ms = totalMs % 1000;
    const auto fraction =
        precision == Precision::milliseconds ? juce::String(ms).paddedLeft('0', 3) : juce::String(ms / 100);

    return juce::String(minutes) + ":" + juce::String(secs).paddedLeft('0', 2) + "." + fraction;
}

double parseMinSec(const juce::String& text)
{
    const auto t = text.trim();
    const auto seconds = t.containsChar(':') ? t.upToFirstOccurrenceOf(":", false, false).getDoubleValue() * 60.0 +
                                                   t.fromFirstOccurrenceOf(":", false, false).getDoubleValue()
                                             : t.getDoubleValue();
    return juce::jmax(0.0, seconds);
}

juce::String formatBarsBeatsSixteenths(double beats, int beatsPerBar, MusicalKind kind, int barFieldWidth)
{
    const auto bpb = static_cast<double>(juce::jmax(1, beatsPerBar));

    // Nudge up slightly so values a hair under a boundary (float noise) don't show one sixteenth early.
    const auto total = juce::jmax(0.0, beats) + 1.0e-6;
    const auto bar = std::floor(total / bpb);
    const auto inBar = total - bar * bpb;
    const auto beat = std::floor(inBar);
    const auto sixteenth = std::floor((inBar - beat) / sixteenthBeats);

    const int offset = kind == MusicalKind::position ? 1 : 0;
    return juce::String(static_cast<int>(bar) + offset).paddedLeft(' ', barFieldWidth) + ". " +
           juce::String(static_cast<int>(beat) + offset) + ". " + juce::String(static_cast<int>(sixteenth) + offset);
}

double parseBarsBeatsSixteenths(const juce::String& text, int beatsPerBar, MusicalKind kind)
{
    auto parts = juce::StringArray::fromTokens(text.trim(), ".:, ", "");
    parts.removeEmptyStrings();

    const double offset = kind == MusicalKind::position ? 1.0 : 0.0;
    auto part = [&](int index) { return index < parts.size() ? parts[index].getDoubleValue() : offset; };

    const auto bpb = static_cast<double>(juce::jmax(1, beatsPerBar));
    return juce::jmax(0.0, (part(0) - offset) * bpb + (part(1) - offset) + (part(2) - offset) * sixteenthBeats);
}

} // namespace gedit::core::timeformat
