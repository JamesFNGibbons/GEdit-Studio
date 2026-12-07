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
#include "DSP/Analysis/TrackAnalyser.h"
#include "IO/Analysis/AnalysisCache.h"
#include "IO/AudioFormats.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace gedit::engine
{

/** Background job: detect an audio file's tempo, beat grid and key, from the analysis cache if it has them.

    Run it on the app's core::JobQueue. Keep getResult() before handing the job to the queue and
    read it in the completion callback once the job has succeeded.

    With a cache, the file's content hash is computed on the worker and the cache is checked first: a hit
    finishes at once without decoding. On a miss the file is decoded at its own sample rate (progress 0 to
    0.4), analysed (0.4 to 1.0, following the analyser's own progress) and the result is saved to the cache.
    The decoded audio is freed as soon as the analysis is done. */
class AnalysisJob : public core::Job
{
public:
    /** `cache` may be nullptr (always analyse); it must outlive the job. Any thread. */
    AnalysisJob(io::AudioFormats& formats, const io::AnalysisCache* cache, juce::File file,
                dsp::analysis::AnalysisOptions options = {});

    /** Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The file being analysed. Any thread. */
    const juce::File& getFile() const noexcept { return file; }

    /** Filled in when run() succeeds. Read it on the message thread after completion. */
    std::shared_ptr<const dsp::analysis::TrackAnalysis> getResult() const noexcept { return result; }

    /** True once run() has succeeded with a result from the cache. Read it after completion. */
    bool wasFromCache() const noexcept { return fromCache; }

private:
    /** Decodes and analyses the file (the cache-miss path). Worker thread. */
    juce::Result analyse(core::JobContext& context, dsp::analysis::TrackAnalysis& analysis) const;

    io::AudioFormats& formats;
    const io::AnalysisCache* cache;
    juce::File file;
    dsp::analysis::AnalysisOptions options;
    std::shared_ptr<dsp::analysis::TrackAnalysis> result = std::make_shared<dsp::analysis::TrackAnalysis>();
    bool fromCache = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AnalysisJob)
};

} // namespace gedit::engine
