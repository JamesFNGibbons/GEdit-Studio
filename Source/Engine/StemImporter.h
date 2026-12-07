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

#include "Core/Jobs/JobQueue.h"
#include "Engine/DecodeJob.h"
#include "Model/Edit.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace gedit::engine
{

class AudioEngine;

/** Puts separated stems on the arrangement: each stem file is decoded by a DecodeJob on a core::JobQueue
    and, once all of them are in, they go onto new tracks below the track they came from, lined up with
    its clips (model::Edit::addTracksMirroring, one undo step).

    If the track is gone by then, nothing changes. Files that fail are reported and the rest are still
    added. Owned by the app next to the queue it uses, which must outlive it; destroying it cancels its
    imports without calling back. Message thread only. */
class StemImporter
{
public:
    /** A stem to import: its track name ("Vocals") and its file. */
    struct StemFile
    {
        juce::String name;
        juce::File file;
    };

    /** How an import went. */
    struct Outcome
    {
        std::vector<juce::Uuid> tracks; ///< the new tracks, in order
        juce::StringArray errors;       ///< a message (naming the file) for each file that failed
        bool cancelled = false;
    };

    using Callback = std::function<void(const Outcome&)>;

    StemImporter(AudioEngine& engine, model::Edit& edit, core::JobQueue& queue);
    ~StemImporter();

    /** Decode `stems` and put them below `trackId`. `onDone` (optional) is called on the message thread
        once they have been added, failed or been cancelled. Nothing happens if there are no stems. */
    void importStems(const juce::Uuid& trackId, std::vector<StemFile> stems, Callback onDone = {});

    /** Cancel every import that hasn't been applied yet. Their callbacks still come, cancelled. */
    void cancelAll();

private:
    struct Import;
    void jobFinished(juce::int64 id, size_t index, const juce::Result& result);

    AudioEngine& engine;
    model::Edit& edit;
    core::JobQueue& queue;
    juce::int64 nextId = 1;
    std::map<juce::int64, std::unique_ptr<Import>> imports;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemImporter)
};

} // namespace gedit::engine
