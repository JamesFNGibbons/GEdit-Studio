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

#include "IO/AudioExportSettings.h"

#include <cmath>

namespace gedit::io
{

juce::Result AudioExportSettings::validate() const
{
    const auto depths = getSupportedBitDepths(format);
    if (depths.isEmpty())
        return juce::Result::fail("Unknown export format.");

    if (!depths.contains(bitDepth))
    {
        juce::String supported;
        for (int i = 0; i < depths.size(); ++i)
        {
            if (i > 0)
                supported << (i == depths.size() - 1 ? " or " : ", ");
            supported << (depths[i] == 32 ? juce::String("32-bit float") : juce::String(depths[i]) + "-bit");
        }
        return juce::Result::fail(getFormatName(format) + " supports " + supported + ", not " + juce::String(bitDepth) +
                                  "-bit.");
    }

    const auto keepsBufferRate = juce::exactlyEqual(sampleRate, 0.0);
    if (!keepsBufferRate && !(std::isfinite(sampleRate) && sampleRate >= minSampleRate && sampleRate <= maxSampleRate))
        return juce::Result::fail("The sample rate must be between " + juce::String(minSampleRate / 1000.0, 0) +
                                  " kHz and " + juce::String(maxSampleRate / 1000.0, 0) + " kHz.");

    return juce::Result::ok();
}

juce::String AudioExportSettings::getFileExtension(Format format)
{
    switch (format)
    {
        case Format::wav: return ".wav";
        case Format::aiff: return ".aiff";
        case Format::flac: return ".flac";
    }
    return {};
}

juce::String AudioExportSettings::getFormatName(Format format)
{
    switch (format)
    {
        case Format::wav: return "WAV";
        case Format::aiff: return "AIFF";
        case Format::flac: return "FLAC";
    }
    return {};
}

juce::Array<int> AudioExportSettings::getSupportedBitDepths(Format format)
{
    switch (format)
    {
        case Format::wav: return {16, 24, 32};
        case Format::aiff:
        case Format::flac: return {16, 24};
    }
    return {};
}

} // namespace gedit::io
