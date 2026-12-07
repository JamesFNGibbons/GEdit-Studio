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

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <functional>

namespace gedit::io
{

class AudioFormats;

/** Which resampler AudioDecoder uses when the target rate differs from the file's. */
enum class ResampleQuality
{
    /** Lagrange interpolation (detail::resample): fast, good enough for playback. The default. */
    standard,
    /** Kaiser-windowed sinc (dsp::SincResampler): flat to 20 kHz, over 100 dB of alias and image
        rejection, several times slower. For offline work such as feeding neural models. */
    high
};

/** A whole audio file decoded into memory. */
struct DecodedAudio
{
    /** Always two channels (a mono file is duplicated to both), at `sampleRate`. */
    juce::AudioBuffer<float> buffer;
    /** Rate of `buffer`: the requested target rate, or the file's own rate. */
    double sampleRate = 0.0;
    /** Length of the source file in seconds (unchanged by resampling). */
    double lengthSeconds = 0.0;
    /** Channel count of the file itself (1 for mono). */
    int sourceChannels = 0;
    /** Sample rate of the file itself. */
    double sourceSampleRate = 0.0;
    /** Where the sound starts, in seconds: the first sample within soundThresholdDb of the loudest
        one (0 for a silent file). Before it is silence, or dither and noise far below the music. */
    double soundStartSeconds = 0.0;

    /** How far below the file's peak a sample still counts as sound. */
    static constexpr float soundThresholdDb = -60.0f;

    /** The first sample of `buffer` (any channel) within soundThresholdDb of its peak, in seconds at
        `sampleRate`; 0 if the buffer is silent. Any thread. */
    static double findSoundStart(const juce::AudioBuffer<float>& buffer, double sampleRate) noexcept;
};

/** Decodes whole audio files into stereo buffers, optionally resampled to a target rate.

    The output is always stereo: a mono file is duplicated to both channels and files with more
    than two channels keep their first two. When a target rate is given and differs from the file's,
    the audio is resampled once here (by default Lagrange interpolation with its latency compensated,
    see detail::resample; or dsp::SincResampler with ResampleQuality::high) so a player can then
    play it sample-for-sample.

    Decoding runs in chunks; an optional cancel flag is checked between chunks (and between
    resampling chunks), so a background job can be abandoned promptly.

    Holds a reference to the app's AudioFormats, which must outlive it. Stateless otherwise: decode()
    may be called from the message thread or any background thread, concurrently. Never from the
    audio thread (it allocates and does file I/O). */
class AudioDecoder
{
public:
    /** Message thread. */
    explicit AudioDecoder(AudioFormats& formatsToUse) noexcept : formats(formatsToUse) {}

    /** Decodes `file` into `out`.

        @param targetSampleRate  rate to resample to; <= 0 (or equal to the file's rate) keeps the
                                 file's rate
        @param cancel            optional flag; when it becomes true, decoding stops at the next
                                 chunk and a failed Result is returned
        @param onProgress        optional; called on the calling thread with the proportion done
                                 (0..1) after each chunk read, and with 1 at the end
        @param quality           the resampler to use if resampling (see ResampleQuality)

        On failure `out` is left unchanged and the Result's message says why, in words a user can
        understand (missing, unreadable or unsupported file, no audio, too long, cancelled).
        Message thread or background thread. */
    juce::Result decode(const juce::File& file, double targetSampleRate, DecodedAudio& out,
                        const std::atomic<bool>* cancel = nullptr, const std::function<void(double)>& onProgress = {},
                        ResampleQuality quality = ResampleQuality::standard) const;

private:
    AudioFormats& formats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioDecoder)
};

} // namespace gedit::io
