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

#include "Core/Jobs/Job.h"
#include "DSP/Restoration/Restoration.h"
#include "Engine/RestoreProcessing.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <functional>

namespace gedit::io
{
class ContentHash;
}

namespace gedit::engine
{

/** What to restore: a file and the restoration settings. */
struct RestoreRequest
{
    juce::File audioFile;
    dsp::RestorationSettings settings;
};

/** How a restore ended. On success `file` is the restored float32 WAV (the source's rate and length,
    sample-aligned with it) and `settings` the settings as a tree, for model::Edit::useRestoredAudio.
    On failure (or cancellation, core::Job::isCancelledResult()) `file` is empty. */
struct RestoreResult
{
    juce::Result result = juce::Result::ok();
    juce::File file;
    double lengthSeconds = 0.0;
    juce::ValueTree settings;
    bool fromCache = false; ///< an earlier restore of the same audio and settings was reused
};

/** Where restored files are cached and which processor makes them. The defaults are the app's; tests
    replace them. */
struct RestoreOptions
{
    juce::File cacheFolder;                   // empty: RestoreJob::getDefaultCacheFolder()
    RestoreProcessing::Factory makeProcessor; // empty: dsp::RestorationProcessor
    juce::String processorId;                 // part of the cache key (e.g. a fake's name in tests)
    juce::ValueTree settingsTree;             // invalid: request.settings.toValueTree()
};

/** Background job: restore a whole audio file (de-click, de-crackle, de-hiss, de-hum, de-clip as the
    settings say) into a float32 WAV in the restore cache, "GEdit Studio Restored/<key>.wav" next to
    the other caches, keyed by the source's content and the settings (getCacheKey()). A repeat run on
    the same audio and settings reuses the cached file.

    Memory: it all streams. The source is read block by block (io::AudioStreamReader, two channels at
    its own rate), the processor works through it (RestoreProcessing::process) and the restored audio
    goes straight to the file (io::AudioStreamWriter: written atomically, put in place only when the
    whole file is done), so only a few blocks are held however long the track.

    Add it to the app's core::JobQueue; progress, status ("Restoring track.wav · 42%") and cancel go
    through its JobContext. `onFinished` is called exactly once, on the message thread, when run()
    ends (also on failure and cancellation). */
class RestoreJob final : public core::Job
{
public:
    /** Any thread. */
    RestoreJob(RestoreRequest request, std::function<void(RestoreResult)> onFinished, RestoreOptions options = {});

    /** Does the work and posts the result to the message thread. Worker thread. */
    juce::Result run(core::JobContext& context) override;

    /** The work of run(), returning the result instead of posting it. Worker thread. */
    static RestoreResult restore(const RestoreRequest& request, const RestoreOptions& options,
                                 core::JobContext& context);

    /** Bump when the restoration's output for the same settings changes, so old cached files aren't
        reused. */
    static constexpr int cacheVersion = 1;

    /** The cache file name (without ".wav") for a source with content `hash` restored with `settings`
        by `processorId`'s processor: "<content hash>-<16 hex digits of the settings>". The same inputs
        always give the same key; any change to the settings gives another. Any thread. */
    static juce::String getCacheKey(const io::ContentHash& hash, const juce::ValueTree& settings,
                                    const juce::String& processorId = {});

    /** "GEdit Studio Restored" next to the settings file. Any thread. */
    static juce::File getDefaultCacheFolder();

private:
    RestoreRequest request;
    std::function<void(RestoreResult)> onFinished;
    RestoreOptions options;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestoreJob)
};

} // namespace gedit::engine
