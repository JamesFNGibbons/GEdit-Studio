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

namespace gedit::io
{

class AudioFormats;

/** Writes an in-memory buffer to an audio file (WAV, AIFF or FLAC), atomically.

    Every write runs the same pipeline:
    1. Validate the AudioExportSettings.
    2. Resample, if settings.sampleRate is set and differs from the buffer's rate, with the same
       resampler the decoder uses (detail::resample), so export and import agree on timing.
    3. Prepare for quantisation (integer bit depths only). This stage is the extension point for
       dither: a dither stage from the dsp layer will run here, on the final-rate float samples,
       just before they are clamped to [-1, 1] and rounded to the target bit depth. Today the
       stage only clamps; 32-bit float output skips it and is written untouched.
    4. Encode through AtomicFileWriter, so a failed export never leaves a partial file and never
       damages an existing file at `target`.

    Holds a reference to the app's AudioFormats, which must outlive it. Stateless otherwise.
    Message thread or background thread (exports are meant to run in the background); never the
    audio thread. */
class AudioFileWriter
{
public:
    /** Message thread. */
    explicit AudioFileWriter(AudioFormats& formatsToUse) noexcept : formats(formatsToUse) {}

    /** Writes `buffer` (all its channels, at `bufferSampleRate`) to `target` using `settings`.

        `target` is written exactly as named; use settings.getFileExtension() when choosing it. Its
        parent folder is created if needed. Returns a failure with a user-readable message if the
        settings are invalid, the buffer is empty or the file can't be written.
        Message thread or background thread. */
    juce::Result write(const juce::AudioBuffer<float>& buffer, double bufferSampleRate,
                       const AudioExportSettings& settings, const juce::File& target) const;

private:
    AudioFormats& formats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioFileWriter)
};

} // namespace gedit::io
