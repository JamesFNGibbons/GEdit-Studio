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

#include "IO/AtomicFileWriter.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

namespace gedit::io
{

class AudioFormats;

/** Writes a float32 WAV block by block, for audio produced over a long job (separated stems) that
    shouldn't be held in memory whole. The file is written through AtomicOutputFile: nothing appears
    at the target until commit() succeeds, and a writer destroyed before that leaves the target as it
    was. The samples are stored exactly as given, as AudioFileWriter does for 32-bit float WAV.

    Holds a reference to the app's AudioFormats, which must outlive it. One thread at a time; any
    thread except the audio thread. */
class AudioStreamWriter
{
public:
    explicit AudioStreamWriter(AudioFormats& formatsToUse) noexcept : formats(formatsToUse) {}
    ~AudioStreamWriter();

    /** Starts a `numChannels`-channel WAV at `sampleRate` for `target`. Fails with a message a user
        can understand. */
    juce::Result open(const juce::File& target, double sampleRate, int numChannels);

    /** Appends `numSamples` samples of `buffer` (its first numChannels channels) from `startSample`. */
    juce::Result write(const juce::AudioBuffer<float>& buffer, int startSample, int numSamples);

    /** Samples written so far. */
    juce::int64 getNumSamplesWritten() const noexcept { return written; }

    /** Finishes the file (header sizes) and replaces the target with it. */
    juce::Result commit();

private:
    AudioFormats& formats;
    AtomicOutputFile file;
    std::unique_ptr<juce::AudioFormatWriter> writer;
    int channels = 0;
    juce::int64 written = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioStreamWriter)
};

} // namespace gedit::io
