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

#include "IO/AudioExportSettings.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <functional>

namespace gedit::io::detail
{

/** Encodes audio to MP3 with libmp3lame (LAME 3.100, see THIRD_PARTY_NOTICES.md), streaming the
    file into any seekable juce::OutputStream. AudioFileWriter uses it for AudioExportSettings's
    MP3 format, inside an AtomicFileWriter.

    The stream gets, in order:
    1. an ID3v2 tag with the title and artist (TIT2 / TPE1), if either is set: ISO-8859-1 text
       when every character fits, UTF-16 otherwise;
    2. the LAME info frame (Xing/Info header with the frame count, encoder delay and padding, so
       players show the right length for VBR and can play gaplessly). LAME only knows its contents
       at the end, so a placeholder frame is written first and overwritten after the last frame;
    3. the audio frames.

    Static only. Allocates: message or background thread, never the audio thread. */
class Mp3Encoder
{
public:
    /** Called between chunks with the share of the audio encoded so far (0 to 1). */
    using Progress = std::function<void(double)>;

    /** Encodes all of `samples` (one or two channels, already clamped to [-1, 1]) at `sampleRate`
        (32, 44.1 or 48 kHz, see AudioExportSettings::isMp3SampleRate()) into `out`, using the
        bitrate, mode, title and artist from `settings`.

        `out` should be seekable to get the final LAME info frame; if it isn't, the placeholder
        stays (the file still plays, but VBR lengths may show wrongly). `cancel` (optional) is
        checked between chunks. Returns a failure with a user-readable message if the input can't be
        encoded, LAME fails, the stream can't be written or the encode was cancelled. */
    static juce::Result encode(const juce::AudioBuffer<float>& samples, double sampleRate,
                               const AudioExportSettings& settings, juce::OutputStream& out,
                               const std::atomic<bool>* cancel = nullptr, const Progress& progress = {});

    /** LAME's version, e.g. "3.100". Any thread. */
    static juce::String getLameVersion();

private:
    Mp3Encoder() = delete;
};

} // namespace gedit::io::detail
