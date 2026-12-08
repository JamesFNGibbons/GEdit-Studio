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

#include "AI/Stems.h"
#include "Engine/StemSeparationJob.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <vector>

namespace gedit::io
{
class SampleSpool;
}

namespace gedit::engine
{

/** The stems of a running separation as far as they have been written, for the Stems panel: a
    waveform of each that fills in as the separator gets further, and audio to audition what is
    done so far.

    Give it to a StemSeparationJob (StemSeparationOptions::observer). On the job's worker thread,
    separationStarted() sizes everything once (the track's length is known by then), and each
    stemWritten() adds that stem's samples:
      - peaks: the min and max of both channels over every samplesPerPeak samples, into an array
        allocated up front (about 50k peaks per stem for a 10-minute track), published with an
        atomic count (release). A reader loads the count (acquire) and reads only peaks below it,
        which the writer never touches again: no locks, nothing reallocated, bounded memory.
      - audio: appended to a scratch io::SampleSpool per stem (a raw float file in the temp folder,
        deleted when the preview and every audition of it have gone), which publishes its own
        frame count the same way.

    Readers (the panel's paint, any thread but the worker) use hasStarted() first; before that,
    every count is 0. createAudition() makes a source that plays what is separated so far from the
    stem's spool; it reads files, so it is for AudioEngine::previewSource, whose read-ahead thread
    pulls from it (never the audio thread).

    Stems are indexed as in the request (the order given to the constructor). */
class StemPreview final : public StemSeparationObserver
{
public:
    /** Samples (at the source's rate) summarised by one peak. */
    static constexpr int samplesPerPeak = 512;

    /** The lowest and highest sample of both channels over samplesPerPeak samples. */
    struct Peak
    {
        float minimum = 0.0f;
        float maximum = 0.0f;
    };

    /** `stems`: the stems the separation will write, in the request's order. `spoolFolder`: where
        the audition audio goes; an empty File means waveforms only (no auditioning). Any thread. */
    StemPreview(std::vector<ai::Stem> stems, juce::File spoolFolder);
    ~StemPreview() override;

    /** "GEdit Studio Stem Previews" in the system temp folder. Any thread. */
    static juce::File getDefaultSpoolFolder();

    // --- any thread ------------------------------------------------------------------------------
    const std::vector<ai::Stem>& getStems() const noexcept { return stems; }
    size_t getNumStems() const noexcept { return stems.size(); }

    /** True once the separation has started writing (separationStarted()). */
    bool hasStarted() const noexcept { return started.load(std::memory_order_acquire); }
    /** Every stem's length in samples, and their rate (the source's). 0 before hasStarted(). */
    juce::int64 getLength() const noexcept;
    double getSampleRate() const noexcept;

    /** Peaks each stem will have when it is complete (0 before hasStarted()). */
    int getNumPeaks() const noexcept;
    /** Peaks of `stem` ready to read: 0..getNumPeaks(), only ever growing. */
    int getNumPeaksReady(size_t stem) const noexcept;
    /** Peak `index` of `stem`; `index` must be below getNumPeaksReady(stem). */
    Peak getPeak(size_t stem, int index) const noexcept;
    /** Samples of `stem` written so far, 0..getLength(). */
    juce::int64 getNumSamplesReady(size_t stem) const noexcept;
    /** True when every stem has all its samples. */
    bool isComplete() const noexcept;

    /** Samples of `stem` that can be auditioned now (0 without a spool). */
    juce::int64 getNumSamplesAudible(size_t stem) const noexcept;

    /** A source playing `stem`'s audio, at getSampleRate(), up to what has been separated now
        (getNumSamplesAudible()), then silence. Null if there is nothing to play yet. It reads its
        spool file in getNextAudioBlock, so only ever hand it to AudioEngine::previewSource (read
        ahead on the preview thread). Message thread. */
    std::unique_ptr<juce::PositionableAudioSource> createAudition(size_t stem) const;

    // --- StemSeparationObserver: the job's worker thread ------------------------------------------
    void separationStarted(const std::vector<ai::Stem>& stemsStarted, int length, double sampleRate) override;
    void stemWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples) override;

private:
    /** One stem's peaks, audio and writing state. */
    struct Lane
    {
        std::unique_ptr<Peak[]> peaks;            // getNumPeaks() of them; set before `started`
        std::shared_ptr<io::SampleSpool> spool;   // set before `started`; null: no auditioning
        std::atomic<int> peaksReady{0};           // published peaks
        std::atomic<juce::int64> samplesReady{0}; // published samples

        // Worker thread only.
        juce::int64 written = 0;
        Peak pending;
        int pendingCount = 0; // samples in `pending`
        bool spoolFailed = false;
    };

    const std::vector<ai::Stem> stems;
    const juce::File spoolFolder;
    std::vector<std::unique_ptr<Lane>> lanes; // one per stem, made in the constructor

    // Set once by separationStarted, before `started` (release).
    juce::int64 totalLength = 0;
    double rate = 0.0;
    int numPeaks = 0;
    std::atomic<bool> started{false};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemPreview)
};

} // namespace gedit::engine
