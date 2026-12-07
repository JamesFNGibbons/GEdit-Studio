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

#include <array>
#include <cmath>

namespace gedit::io
{

namespace
{
/** "16, 24 or 32" style lists for error messages. */
template <typename Describe>
juce::String listOf(const juce::Array<int>& values, Describe describe)
{
    juce::String text;
    for (int i = 0; i < values.size(); ++i)
    {
        if (i > 0)
            text << (i == values.size() - 1 ? " or " : ", ");
        text << describe(values[i]);
    }
    return text;
}

/** Typical average bitrates of LAME 3.100's VBR presets V0 to V5 (from LAME's documentation). */
constexpr std::array<double, 6> vbrTypicalKbps{245.0, 225.0, 190.0, 175.0, 165.0, 130.0};
} // namespace

juce::Result AudioExportSettings::validate() const
{
    const auto keepsBufferRate = juce::exactlyEqual(sampleRate, 0.0);
    const auto rateInRange = std::isfinite(sampleRate) && sampleRate >= minSampleRate && sampleRate <= maxSampleRate;

    if (format == Format::mp3)
    {
        if (bitrateMode != BitrateMode::cbr && bitrateMode != BitrateMode::vbr)
            return juce::Result::fail("Unknown MP3 bitrate mode.");

        const auto bitrates = getSupportedBitrates();
        if (!bitrates.contains(bitrateKbps))
            return juce::Result::fail("MP3 supports " + listOf(bitrates, [](int k) { return juce::String(k); }) +
                                      " kbps, not " + juce::String(bitrateKbps) + " kbps.");

        if (!keepsBufferRate && !(rateInRange && isMp3SampleRate(sampleRate)))
            return juce::Result::fail("MP3 files can be written at 32, 44.1 or 48 kHz.");

        return juce::Result::ok();
    }

    const auto depths = getSupportedBitDepths(format);
    if (depths.isEmpty())
        return juce::Result::fail("Unknown export format.");

    if (!depths.contains(bitDepth))
        return juce::Result::fail(
            getFormatName(format) + " supports " +
            listOf(depths, [](int d) { return d == 32 ? juce::String("32-bit float") : juce::String(d) + "-bit"; }) +
            ", not " + juce::String(bitDepth) + "-bit.");

    if (!keepsBufferRate && !rateInRange)
        return juce::Result::fail("The sample rate must be between " + juce::String(minSampleRate / 1000.0, 0) +
                                  " kHz and " + juce::String(maxSampleRate / 1000.0, 0) + " kHz.");

    return juce::Result::ok();
}

double AudioExportSettings::getFileSampleRate(double bufferRate) const noexcept
{
    const auto rate = sampleRate > 0.0 ? sampleRate : bufferRate;
    if (format != Format::mp3 || isMp3SampleRate(rate))
        return rate;

    // 22.05, 88.2, 176.4 kHz... stay in the 44.1 kHz family; everything else goes to 48 kHz.
    const auto ratio = rate / 11025.0;
    return juce::approximatelyEqual(ratio, std::round(ratio)) ? 44100.0 : 48000.0;
}

juce::String AudioExportSettings::getQualityName() const
{
    if (format == Format::mp3)
        return bitrateMode == BitrateMode::vbr
                   ? "VBR, about " + juce::String(getVbrTypicalKbps(getVbrQuality(bitrateKbps))) + " kbps"
                   : juce::String(bitrateKbps) + " kbps CBR";

    return isFloatingPoint() ? juce::String("32-bit float") : juce::String(bitDepth) + "-bit";
}

juce::String AudioExportSettings::getFileExtension(Format format)
{
    switch (format)
    {
        case Format::wav: return ".wav";
        case Format::aiff: return ".aiff";
        case Format::flac: return ".flac";
        case Format::mp3: return ".mp3";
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
        case Format::mp3: return "MP3";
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
        case Format::mp3: return {};
    }
    return {};
}

juce::Array<int> AudioExportSettings::getSupportedBitrates() { return {128, 160, 192, 224, 256, 320}; }

bool AudioExportSettings::isMp3SampleRate(double rate) noexcept
{
    return juce::approximatelyEqual(rate, 32000.0) || juce::approximatelyEqual(rate, 44100.0) ||
           juce::approximatelyEqual(rate, 48000.0);
}

float AudioExportSettings::getVbrQuality(int kbps) noexcept
{
    const auto target = static_cast<double>(kbps);
    if (target >= vbrTypicalKbps.front())
        return 0.0f;

    for (size_t q = 1; q < vbrTypicalKbps.size(); ++q)
    {
        const auto higher = vbrTypicalKbps[q - 1];
        const auto lower = vbrTypicalKbps[q];
        if (target >= lower)
            return static_cast<float>(static_cast<double>(q) - (target - lower) / (higher - lower));
    }
    return static_cast<float>(vbrTypicalKbps.size() - 1);
}

int AudioExportSettings::getVbrTypicalKbps(float quality) noexcept
{
    const auto last = static_cast<double>(vbrTypicalKbps.size() - 1);
    const auto q = juce::jlimit(0.0, last, static_cast<double>(quality));
    const auto index = juce::jmin(static_cast<size_t>(q), vbrTypicalKbps.size() - 2);
    const auto fraction = q - static_cast<double>(index);
    const auto kbps = vbrTypicalKbps[index] + fraction * (vbrTypicalKbps[index + 1] - vbrTypicalKbps[index]);
    return static_cast<int>(std::lround(kbps / 5.0)) * 5;
}

} // namespace gedit::io
