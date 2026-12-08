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

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

namespace gedit::io
{

class AudioFormats;

/** Reads an audio file from start to end in blocks, for jobs that go through a whole track without
    holding it in memory (stem separation). The streaming counterpart of AudioDecoder: the same files
    open, they fail with the same messages, and the samples are exactly the ones decode() gives at the
    file's own rate. Always stereo: a mono file is duplicated to both channels, a file with more
    channels gives its first two.

    Holds a reference to the app's AudioFormats, which must outlive it. Message thread or background
    thread (one thread at a time per reader); never the audio thread. */
class AudioStreamReader
{
public:
    explicit AudioStreamReader(AudioFormats& formatsToUse) noexcept : formats(formatsToUse) {}

    /** Opens `file` and moves to its start. On failure the reader is closed and the message says
        why, as AudioDecoder::decode does. */
    juce::Result open(const juce::File& file);

    bool isOpen() const noexcept { return reader != nullptr; }

    /** The file's own sample rate (0 when closed). */
    double getSampleRate() const noexcept { return sampleRate; }

    /** Length in samples at getSampleRate() (0 when closed). */
    int getLength() const noexcept { return length; }

    /** Channels in the file itself (1 for mono; 0 when closed). */
    int getSourceChannels() const noexcept { return sourceChannels; }

    /** Samples read so far (at most getLength()): where the next read() starts. */
    int getPosition() const noexcept { return position; }

    /** Reads the next `numSamples` samples into `dest` (which must have exactly two channels) from
        `destStart`, and moves on. Samples past the end of the file are zeros. Fails if the reader
        isn't open, `dest` is too small or the file can't be decoded. */
    juce::Result read(juce::AudioBuffer<float>& dest, int destStart, int numSamples);

    /** Moves to `newPosition` (clamped to 0..getLength()), so the next read() starts there: for jobs
        that read parts of a file out of order (restoration's assessment and previews). Does nothing
        when closed. */
    void seek(juce::int64 newPosition) noexcept;

private:
    AudioFormats& formats;
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::String name;
    double sampleRate = 0.0;
    int length = 0, sourceChannels = 0, position = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioStreamReader)
};

} // namespace gedit::io
