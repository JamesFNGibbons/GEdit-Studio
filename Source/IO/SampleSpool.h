/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <vector>

namespace gedit::io
{

/** A scratch file of raw audio that one thread appends to while others read back what it has
    already written: how the Stems panel auditions a stem that is still being separated (a WAV being
    written can't be read reliably until it is finished).

    The file is headerless native-endian float32, frames interleaved. append() writes and flushes a
    block and only then advances getNumFrames() (release); a Reader reads at most getNumFrames()
    frames (acquire), so it never sees a frame that isn't fully on disk. The file is a scratch file:
    it is deleted when the spool is destroyed, which happens only once every Reader has gone (they
    hold the spool).

    Threads: one writer thread calls append(); getNumFrames() is any thread; each Reader is used by
    one thread at a time (never the audio thread: it does file I/O). */
class SampleSpool
{
public:
    /** Creates (or empties) `file` and returns a spool writing `numChannels`-channel frames to it.
        Returns nullptr, with `error` set to a message a user can understand, if it can't. */
    static std::shared_ptr<SampleSpool> create(const juce::File& file, int numChannels, juce::Result& error);

    /** Closes and deletes the file. */
    ~SampleSpool();

    /** Appends `numSamples` frames of `buffer` (its first getNumChannels() channels; missing
        channels are written as silence) from `startSample`, then publishes them. Writer thread. */
    juce::Result append(const juce::AudioBuffer<float>& buffer, int startSample, int numSamples);

    /** Writes `numSamples` frames of `buffer` from `startSample` at frame `startFrame` (anywhere:
        before, over or past what is there; a gap left past the end reads as silence), then
        publishes up to the furthest frame written. For audio that arrives out of order (a
        separation that starts at the playhead): getNumFrames() is then only how far the file
        reaches, and the writer must tell readers itself which frames are final. Writer thread. */
    juce::Result writeAt(juce::int64 startFrame, const juce::AudioBuffer<float>& buffer, int startSample,
                         int numSamples);

    /** Frames fully written and readable. Only ever grows. Any thread. */
    juce::int64 getNumFrames() const noexcept { return frames.load(std::memory_order_acquire); }

    int getNumChannels() const noexcept { return channels; }
    const juce::File& getFile() const noexcept { return file; }

    /** Reads frames a spool has published. Holds the spool, so the file stays until it goes.
        One thread at a time; not the audio thread. */
    class Reader
    {
    public:
        explicit Reader(std::shared_ptr<const SampleSpool> spoolToRead);

        /** Reads frames [startFrame, startFrame + numFrames) into `dest` from `destStart`, as far as
            the spool has published them; the rest of the range (and any channel of `dest` beyond
            the spool's) is cleared. Returns the number of frames read (0 if none could be). */
        int read(juce::int64 startFrame, juce::AudioBuffer<float>& dest, int destStart, int numFrames);

        const SampleSpool& getSpool() const noexcept { return *spool; }

    private:
        std::shared_ptr<const SampleSpool> spool;
        std::unique_ptr<juce::FileInputStream> stream;
        std::vector<float> scratch;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Reader)
    };

private:
    SampleSpool(juce::File fileToUse, int numChannels, std::unique_ptr<juce::FileOutputStream> out);

    const juce::File file;
    const int channels;
    std::unique_ptr<juce::FileOutputStream> stream; // writer thread
    std::vector<float> interleaved;                 // writer thread
    juce::int64 written = 0;                        // writer thread
    std::atomic<juce::int64> frames{0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleSpool)
};

} // namespace gedit::io
