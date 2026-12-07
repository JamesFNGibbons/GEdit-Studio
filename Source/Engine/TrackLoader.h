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
#include <optional>

namespace gedit::engine
{

class AudioEngine;

/** Adds audio files to the edit without blocking the message thread: each file is decoded by a
    DecodeJob on a core::JobQueue and, once every file of a load has finished, the load is applied
    to the edit in one go.

    A load is one drop or one "open": several files make one track each, in order, as one undo step.
    The edit may change while the files decode, so everything is checked again when the load is
    applied: the insert index is clamped to the tracks there are, the empty track to fill must still
    exist and still be empty (otherwise the files go on new tracks), and a new-edit load only starts
    a new edit if the edit is still empty (otherwise its files are added at the end). Files that fail
    are reported in the Outcome and the rest are still added. A cancelled load changes nothing.

    Owned by the app next to the queue it uses, which must outlive it. Destroying the loader cancels
    its loads without calling back. Message thread only. */
class TrackLoader
{
public:
    /** What to load and where. */
    struct Request
    {
        juce::Array<juce::File> files;
        /** Where the first new track goes (default: the end). */
        std::optional<int> insertIndex;
        /** Where bar 1 of each file lands, in timeline beats (default: the first bar line it fits). */
        std::optional<double> downbeatAtBeats;
        /** An empty track the first file goes onto instead of a new track (it keeps its place,
            settings and id); the rest go below it. */
        std::optional<juce::Uuid> intoTrack;
        /** Start a new edit from the first file (Edit::setSource: no undo history, playback stops
            at beat 0), then add the rest as tracks. Ignored if the edit has tracks by then. */
        bool newEdit = false;
    };

    /** How a load went, passed to its callback. */
    struct Outcome
    {
        /** The tracks the files went onto, in the order of the files that loaded. */
        juce::Array<juce::Uuid> tracks;
        /** The files that loaded, parallel to `tracks`. */
        juce::Array<juce::File> files;
        /** A message (naming the file) for each file that failed. */
        juce::StringArray errors;
        /** The load was cancelled; nothing changed. */
        bool cancelled = false;
        /** The first file started a new edit (Request::newEdit). */
        bool startedNewEdit = false;
        /** With startedNewEdit: the edit right after it started, before the rest were added. */
        model::Edit::ProjectState newEditState;
    };

    using LoadId = juce::int64;
    using Callback = std::function<void(const Outcome&)>;

    /** Message thread. */
    TrackLoader(AudioEngine& engine, model::Edit& edit, core::JobQueue& queue);
    /** Cancels every load; their callbacks are not called. Message thread. */
    ~TrackLoader();

    /** Start decoding `request.files`; `onDone` (optional) is called on the message thread once the
        load has been applied, failed or been cancelled. Returns 0 (and calls nothing) if there are
        no files. Message thread. */
    LoadId load(Request request, Callback onDone = {});

    /** Cancel a load that hasn't been applied yet. Its callback still comes, with
        Outcome::cancelled set. Unknown ids are ignored. Message thread. */
    void cancel(LoadId id);
    /** cancel() for every load. Message thread. */
    void cancelAll();

    /** True while any load is decoding. Message thread. */
    bool isLoading() const noexcept { return !loads.empty(); }

private:
    struct Load;
    void jobFinished(LoadId id, size_t fileIndex, const juce::Result& result);
    Outcome apply(const Load& load);

    AudioEngine& engine;
    model::Edit& edit;
    core::JobQueue& queue;
    LoadId nextId = 1;
    std::map<LoadId, std::unique_ptr<Load>> loads;
    /** Completion callbacks check this, so none reaches a destroyed loader. */
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackLoader)
};

} // namespace gedit::engine
