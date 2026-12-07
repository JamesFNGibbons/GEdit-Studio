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

#include "Core/Jobs/Job.h"
#include "IO/AudioFormats.h"
#include "IO/ContentHash.h"
#include "IO/Peaks/PeakCache.h"
#include "IO/Peaks/PeakData.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <optional>

namespace gedit::engine
{

/** Background job: the waveform peaks (io::PeakData) of an audio file, from the peak cache if it has
    them, otherwise read from the file and then saved to the cache.

    While it reads, the peaks so far are published every few percent through getOutput(), so a view
    can draw the part that's ready (from the start of the file) and repaint as it grows; progress is
    reported through the JobContext as usual. Before that, for long uncompressed files (which seek
    cheaply), a quick approximate preview of the whole file is published (PeakBuilder::readPreview),
    so the whole waveform shows within moments and the exact peaks then replace it from the left.
    Cancelling stops at the next block of audio.

    Run it on a core::JobQueue. Keep getOutput() before handing the job to the queue. */
class PeakBuildJob : public core::Job
{
public:
    /** What the job produces, shared between the worker and whoever started it. */
    class Output
    {
    public:
        /** The newest peaks: partial while the job reads the file, complete once it has succeeded;
            null before anything is ready. Any thread. */
        std::shared_ptr<const io::PeakData> getPeaks() const
        {
            const juce::SpinLock::ScopedLockType sl(lock);
            return peaks;
        }

        /** The quick whole-file preview (PeakData::isApproximate), or null if there is none.
            Draw it where getPeaks() doesn't reach yet. Any thread. */
        std::shared_ptr<const io::PeakData> getPreview() const
        {
            const juce::SpinLock::ScopedLockType sl(lock);
            return preview;
        }

        /** The file's content hash, once the job has succeeded. Message thread, after completion. */
        std::optional<io::ContentHash> hash;
        /** True if the peaks came from the cache rather than the file. Message thread, after completion. */
        bool fromCache = false;

    private:
        friend class PeakBuildJob;
        void setPeaks(std::shared_ptr<const io::PeakData> newPeaks)
        {
            const juce::SpinLock::ScopedLockType sl(lock);
            peaks = std::move(newPeaks);
        }
        void setPreview(std::shared_ptr<const io::PeakData> newPreview)
        {
            const juce::SpinLock::ScopedLockType sl(lock);
            preview = std::move(newPreview);
        }

        mutable juce::SpinLock lock;
        std::shared_ptr<const io::PeakData> peaks, preview;
    };

    /** `cache` may be null (no caching); it and `formats` must outlive the job. Any thread. */
    PeakBuildJob(io::AudioFormats& formats, const io::PeakCache* cache, juce::File file);

    /** Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The file whose peaks are built. Any thread. */
    const juce::File& getFile() const noexcept { return file; }

    /** See Output. Any thread. */
    std::shared_ptr<Output> getOutput() const noexcept { return output; }

private:
    io::AudioFormats& formats;
    const io::PeakCache* cache;
    juce::File file;
    std::shared_ptr<Output> output = std::make_shared<Output>();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PeakBuildJob)
};

} // namespace gedit::engine
