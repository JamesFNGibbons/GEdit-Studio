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

#pragma once

#include <juce_core/juce_core.h>

namespace gedit::io
{

/** What an audio export should produce: file format, bit depth, sample rate and metadata.

    Supported combinations (anything else fails validate()):
    - WAV:  16 or 24-bit integer, or 32-bit float
    - AIFF: 16 or 24-bit integer (JUCE's AIFF writer has no 32-bit float mode)
    - FLAC: 16 or 24-bit integer

    A plain value type, owned by whoever sets up the export (e.g. an export dialog) and passed to
    AudioFileWriter. Any thread. */
struct AudioExportSettings
{
    enum class Format
    {
        wav,
        aiff,
        flac
    };

    Format format = Format::wav;
    /** 16 or 24 (integer PCM), or 32 (32-bit float, WAV only). */
    int bitDepth = 24;
    /** Rate of the written file; 0 keeps the rate of the buffer being written. */
    double sampleRate = 0.0;
    /** Passed to the format's writer as-is (e.g. WAV's BWAV/INFO keys); formats ignore keys they
        don't understand. */
    juce::StringPairArray metadata;

    /** Lowest and highest sample rate accepted (other than 0). */
    static constexpr double minSampleRate = 8000.0;
    static constexpr double maxSampleRate = 384000.0;

    /** Ok if the settings describe a file that can be written, otherwise a failure saying what's
        wrong (e.g. "FLAC supports 16 or 24-bit."). */
    juce::Result validate() const;

    /** True if the samples are written as 32-bit float (no clipping, no quantisation). */
    bool isFloatingPoint() const noexcept { return bitDepth == 32; }

    /** The file extension for `format`, with the dot: ".wav", ".aiff" or ".flac". */
    static juce::String getFileExtension(Format format);
    juce::String getFileExtension() const { return getFileExtension(format); }

    /** A short display name: "WAV", "AIFF" or "FLAC". */
    static juce::String getFormatName(Format format);

    /** The bit depths `format` supports, lowest first. */
    static juce::Array<int> getSupportedBitDepths(Format format);
};

} // namespace gedit::io
