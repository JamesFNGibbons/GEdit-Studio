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
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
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
    stemWritten() (in order) or stemRangeWritten() (anywhere: a separation that starts at the
    playhead and wraps round) adds that stem's samples:
      - audio: written at its place in a scratch io::SampleSpool per stem (a raw float file in the
        temp folder, deleted when the preview and every audition of it have gone);
      - peaks: the min and max of both channels over every samplesPerPeak samples, into an array
        allocated up front (about 50k peaks per stem for a 10-minute track). A peak is written only
        until all its samples have arrived, and never again after that;
      - then the samples are published as ready: each stem keeps its ready stretches as a sorted
        list of ranges (getReadyRanges(), behind a small lock the worker holds only to add one), and
        the ready prefix from sample 0 as atomic counts (getNumSamplesReady(), getNumPeaksReady()).
    So a reader that sees a range ready can read its peaks and play its audio: both were written
    before the range was published. Final samples are never written again (a separation that starts
    over after a GPU failure, separationRestarted(), leaves what is shown).

    Drafts (Ultra, whose final stems only come when its last pass is done): draftWritten() fills
    samples that aren't ready yet exactly as above, so the rows fill in live with the first model's
    output. The final writes then replace them: the audio is overwritten in the spool
    (io::SampleSpool::writeAt), and each peak is gathered aside from the final samples and swapped
    in whole once all of them have arrived; getRevision() goes up so a reader knows to read the
    peaks again. Peaks are single atomic words, so a reader sees a peak either before or after it
    is replaced, never torn; an audition playing a stretch as it is replaced hears one or the other.
    isDraft() says a stem still has draft samples; getPass() / getNumPasses() which pass is running.

    Readers (the panel's paint, any thread but the worker and the audio thread) use hasStarted()
    first; before that, every count is 0. createAudition() makes a source that plays a ready stretch
    of a stem from its spool; it reads files, so it is for AudioEngine::previewSource, whose
    read-ahead thread pulls from it (never the audio thread).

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

    /** Samples [start, end) of a stem. */
    struct Range
    {
        juce::int64 start = 0;
        juce::int64 end = 0;

        juce::int64 getLength() const noexcept { return end - start; }
        bool contains(juce::int64 sample) const noexcept { return sample >= start && sample < end; }
        bool operator==(const Range& other) const noexcept { return start == other.start && end == other.end; }
    };

    /** `stems`: the stems the separation will write, in the request's order. `spoolFolder`: where
        the audition audio goes; an empty File means waveforms only (no auditioning). Any thread. */
    StemPreview(std::vector<ai::Stem> stems, juce::File spoolFolder);
    ~StemPreview() override;

    /** "GEdit Studio Stem Previews" in the system temp folder. Any thread. */
    static juce::File getDefaultSpoolFolder();

    /** Adds [start, end) to `ranges` (sorted, disjoint), merging what touches or overlaps it. Any
        thread. */
    static void addRange(std::vector<Range>& ranges, Range range);

    /** The parts of `range` not covered by `ranges` (sorted, disjoint), in order. Any thread. */
    static std::vector<Range> getUncovered(const std::vector<Range>& ranges, Range range);

    /** The range of `ranges` containing `sample`, or nullopt. Any thread. */
    static std::optional<Range> findRange(const std::vector<Range>& ranges, juce::int64 sample);

    /** True if `ranges` cover every sample of peak `index` of a stem `length` samples long. Any
        thread. */
    static bool isPeakCovered(const std::vector<Range>& ranges, int index, juce::int64 length);

    // --- any thread ------------------------------------------------------------------------------
    const std::vector<ai::Stem>& getStems() const noexcept { return stems; }
    size_t getNumStems() const noexcept { return stems.size(); }

    /** True once the separation has started writing (separationStarted()). */
    bool hasStarted() const noexcept { return started.load(std::memory_order_acquire); }
    /** Every stem's length in samples, and their rate (the source's). 0 before hasStarted(). */
    juce::int64 getLength() const noexcept;
    double getSampleRate() const noexcept;

    /** What the separation is doing (phaseChanged()), or nullopt before it said. */
    std::optional<ai::SeparationPhase> getPhase() const noexcept;
    /** True if the last phase was on the GPU. */
    bool isOnGpu() const noexcept { return gpu.load(std::memory_order_acquire); }

    /** Peaks each stem will have when it is complete (0 before hasStarted()). */
    int getNumPeaks() const noexcept;
    /** Peaks of `stem` ready from the start with none missing: 0..getNumPeaks(), only ever growing. */
    int getNumPeaksReady(size_t stem) const noexcept;
    /** Peak `index` of `stem`. It must be ready: below getNumPeaksReady(stem), or covered by
        getReadyRanges(stem) (isPeakCovered()). */
    Peak getPeak(size_t stem, int index) const noexcept;
    /** Samples of `stem` ready from the start with none missing, 0..getLength(). */
    juce::int64 getNumSamplesReady(size_t stem) const noexcept;
    /** Every ready stretch of `stem`, sorted and disjoint. Takes a short lock: not the audio
        thread. */
    std::vector<Range> getReadyRanges(size_t stem) const;
    /** Where `stem` was last written up to (the "generating" edge), or -1 before any. */
    juce::int64 getLastWrittenEnd(size_t stem) const noexcept;
    /** True when every stem has all its samples (drafts count). */
    bool isComplete() const noexcept;

    /** True while some ready samples of `stem` are drafts the final stems haven't replaced yet. */
    bool isDraft(size_t stem) const noexcept;
    /** Goes up whenever final samples replace drafts of `stem`: peaks read before may have changed. */
    std::uint32_t getRevision(size_t stem) const noexcept;
    /** The pass a separation of several passes is on (1-based) and how many it has; 0 and 0 for a
        single model, or before the first passChanged(). */
    int getPass() const noexcept { return pass.load(std::memory_order_acquire); }
    int getNumPasses() const noexcept { return passes.load(std::memory_order_acquire); }

    /** Samples of `stem` that can be auditioned now, in all its ready stretches (0 without a
        spool). */
    juce::int64 getNumSamplesAudible(size_t stem) const noexcept;

    /** Where an audition of `stem` asked to start at `sample` can play: the ready stretch containing
        it, else the next one after it, else the first. nullopt if nothing can play. Not the audio
        thread. */
    std::optional<Range> getAudibleRange(size_t stem, juce::int64 sample) const;

    /** A source playing `stem`'s audio, at getSampleRate(): positions 0 to the end of the ready
        stretch that contains `fromSample` (only that stretch is meant to be played: start it at
        `fromSample`), then silence. Null if `fromSample` isn't ready. It reads its spool file in
        getNextAudioBlock, so only ever hand it to AudioEngine::previewSource (read ahead on the
        preview thread). Message thread. */
    std::unique_ptr<juce::PositionableAudioSource> createAudition(size_t stem, juce::int64 fromSample = 0) const;

    // --- StemSeparationObserver: the job's worker thread ------------------------------------------
    void separationStarted(const std::vector<ai::Stem>& stemsStarted, int length, double sampleRate) override;
    void stemWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples) override;
    void stemRangeWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, juce::int64 position,
                          int numSamples) override;
    void phaseChanged(ai::SeparationPhase newPhase, bool onGpu) override;
    void separationRestarted() override;
    void passChanged(int newPass, int numPasses) override;
    void draftWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples) override;

private:
    /** One stem's peaks, audio and writing state. */
    struct Lane
    {
        // getNumPeaks() peaks, each a Peak packed into one word (packPeak()); set before `started`.
        std::unique_ptr<std::atomic<std::uint64_t>[]> peaks;
        std::shared_ptr<io::SampleSpool> spool;   // set before `started`; null: no auditioning
        std::atomic<int> peaksReady{0};           // complete peaks from 0
        std::atomic<juce::int64> samplesReady{0}; // ready samples from 0
        std::atomic<juce::int64> audible{0};      // ready samples in all, when the spool works
        std::atomic<juce::int64> edge{-1};        // end of the last stretch written
        std::atomic<juce::int64> readyTotal{0};   // ready samples in all, drafts included
        std::atomic<juce::int64> finalTotal{0};   // final samples in all
        std::atomic<std::uint32_t> revision{0};   // up when final samples replace drafts

        mutable std::mutex rangesLock;
        std::vector<Range> ranges;      // ready; guarded by rangesLock (written only by the worker)
        std::vector<Range> finalRanges; // final (a subset of `ranges`); guarded by rangesLock

        // Worker thread only.
        std::vector<std::uint16_t> covered;      // samples of each peak made ready so far
        std::vector<std::uint16_t> finalCovered; // final samples of each peak so far
        std::vector<Peak> finalPeaks;            // each peak's final samples so far
        juce::int64 cursor = 0;                  // where stemWritten() writes next
        juce::int64 draftCursor = 0;             // where draftWritten() writes next
        bool spoolFailed = false;
        bool drafted = false; // some draft was shown
    };

    /** One stretch into `lane`: the audio, the peaks, then published. A draft (`isFinal` false)
        fills only samples that aren't ready; a final stretch also replaces drafts. */
    void write(Lane& lane, const juce::AudioBuffer<float>& audio, int startSample, juce::int64 position, int numSamples,
               bool isFinal);

    const std::vector<ai::Stem> stems;
    const juce::File spoolFolder;
    std::vector<std::unique_ptr<Lane>> lanes; // one per stem, made in the constructor

    // Set once by separationStarted, before `started` (release).
    juce::int64 totalLength = 0;
    double rate = 0.0;
    int numPeaks = 0;
    std::atomic<bool> started{false};

    std::atomic<int> phase{-1}; // ai::SeparationPhase, or -1
    std::atomic<bool> gpu{false};
    std::atomic<int> pass{0}, passes{0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemPreview)
};

} // namespace gedit::engine
