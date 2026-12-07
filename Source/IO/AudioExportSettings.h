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

/** What an audio export should produce: file format, bit depth or bitrate, sample rate and
    metadata.

    Supported combinations (anything else fails validate()):
    - WAV:  16 or 24-bit integer, or 32-bit float
    - AIFF: 16 or 24-bit integer (JUCE's AIFF writer has no 32-bit float mode)
    - FLAC: 16 or 24-bit integer
    - MP3:  CBR or VBR, 128 to 320 kbps (see getSupportedBitrates()); bitDepth doesn't apply.
            Written at 32, 44.1 or 48 kHz; other rates are converted (see getFileSampleRate()).

    A plain value type, owned by whoever sets up the export (e.g. an export dialog) and passed to
    AudioFileWriter. Any thread. */
struct AudioExportSettings
{
    enum class Format
    {
        wav,
        aiff,
        flac,
        mp3
    };

    /** How an MP3's bitrate is chosen. */
    enum class BitrateMode
    {
        /** Constant: every frame at bitrateKbps. */
        cbr,
        /** Variable: LAME's VBR at the quality whose typical average is nearest bitrateKbps. */
        vbr
    };

    Format format = Format::wav;
    /** 16 or 24 (integer PCM), or 32 (32-bit float, WAV only). Ignored for MP3. */
    int bitDepth = 24;
    /** Rate of the written file; 0 keeps the rate of the buffer being written (for MP3, the
        nearest rate MP3 can store). */
    double sampleRate = 0.0;

    /** MP3 only: constant or variable bitrate. */
    BitrateMode bitrateMode = BitrateMode::cbr;
    /** MP3 only: the bitrate (CBR) or the target average (VBR), one of getSupportedBitrates(). */
    int bitrateKbps = 320;

    /** Track title and artist. Written as ID3v2 tags in MP3 files; the other formats ignore them
        for now. Empty means no tag. */
    juce::String title, artist;

    /** Passed to the format's writer as-is (e.g. WAV's BWAV/INFO keys); formats ignore keys they
        don't understand. Not used for MP3. */
    juce::StringPairArray metadata;

    /** Lowest and highest sample rate accepted (other than 0). */
    static constexpr double minSampleRate = 8000.0;
    static constexpr double maxSampleRate = 384000.0;

    /** Ok if the settings describe a file that can be written, otherwise a failure saying what's
        wrong (e.g. "FLAC supports 16 or 24-bit."). */
    juce::Result validate() const;

    /** True if the samples are written as 32-bit float (no clipping, no quantisation). */
    bool isFloatingPoint() const noexcept { return usesBitDepth(format) && bitDepth == 32; }

    /** The rate the file is written at when the audio is at `bufferRate`: sampleRate if set,
        otherwise `bufferRate`. MP3 maps a rate it can't store to 44.1 kHz (rates in the 44.1 kHz
        family) or 48 kHz (the rest). */
    double getFileSampleRate(double bufferRate) const noexcept;

    /** A short description of the quality: "24-bit", "32-bit float", "320 kbps CBR" or
        "VBR, about 190 kbps". */
    juce::String getQualityName() const;

    /** The file extension for `format`, with the dot: ".wav", ".aiff", ".flac" or ".mp3". */
    static juce::String getFileExtension(Format format);
    juce::String getFileExtension() const { return getFileExtension(format); }

    /** A short display name: "WAV", "AIFF", "FLAC" or "MP3". */
    static juce::String getFormatName(Format format);

    /** True for the PCM formats, which have a bit depth; false for MP3, which has a bitrate. */
    static bool usesBitDepth(Format format) noexcept { return format != Format::mp3; }

    /** The bit depths `format` supports, lowest first; empty for MP3. */
    static juce::Array<int> getSupportedBitDepths(Format format);

    /** The MP3 bitrates offered, in kbps, lowest first: 128, 160, 192, 224, 256 and 320. */
    static juce::Array<int> getSupportedBitrates();

    /** True if an MP3 file can be written at `rate` (32, 44.1 or 48 kHz). */
    static bool isMp3SampleRate(double rate) noexcept;

    /** LAME's VBR quality (0 = best, "V0") whose typical average bitrate is nearest `kbps`, used
        for BitrateMode::vbr: 0 at 245 kbps and above, 5 at 130 kbps and below, interpolated in
        between. */
    static float getVbrQuality(int kbps) noexcept;

    /** The typical average bitrate of LAME's VBR at `quality` (the inverse of getVbrQuality()),
        rounded to 5 kbps. */
    static int getVbrTypicalKbps(float quality) noexcept;
};

} // namespace gedit::io
