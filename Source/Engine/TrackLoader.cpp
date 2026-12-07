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

#include "Engine/TrackLoader.h"

#include "Engine/AudioEngine.h"

#include <vector>

namespace gedit::engine
{

struct TrackLoader::Load
{
    Request request;
    Callback onDone;
    std::vector<core::JobQueue::JobId> jobs;
    std::vector<std::shared_ptr<const DecodedSource>> decoded; // parallel to request.files
    std::vector<juce::Result> results;                         // parallel to request.files
    size_t remaining = 0;
    bool cancelled = false;
};

TrackLoader::TrackLoader(AudioEngine& e, model::Edit& ed, core::JobQueue& q) : engine(e), edit(ed), queue(q) {}

TrackLoader::~TrackLoader()
{
    alive.reset();
    for (const auto& [id, load] : loads)
        for (const auto job : load->jobs)
            queue.cancel(job);
}

TrackLoader::LoadId TrackLoader::load(Request request, Callback onDone)
{
    if (request.files.isEmpty())
        return 0;

    const auto id = nextId++;
    auto entry = std::make_unique<Load>();
    entry->request = std::move(request);
    entry->onDone = std::move(onDone);
    const auto numFiles = static_cast<size_t>(entry->request.files.size());
    entry->remaining = numFiles;
    entry->results.assign(numFiles, juce::Result::ok());
    auto& load = *entry;
    loads[id] = std::move(entry);

    for (size_t i = 0; i < numFiles; ++i)
    {
        auto job = engine.createDecodeJob(load.request.files.getReference(static_cast<int>(i)));
        load.decoded.push_back(job->getResult());
        load.jobs.push_back(queue.add(std::move(job),
                                      [this, weak = std::weak_ptr<bool>(alive), id, i](const juce::Result& result)
                                      {
                                          if (!weak.expired())
                                              jobFinished(id, i, result);
                                      }));
    }
    return id;
}

void TrackLoader::cancel(LoadId id)
{
    const auto it = loads.find(id);
    if (it == loads.end())
        return;
    it->second->cancelled = true;
    // Copied: cancelling a queued job may finish it (and so the load) straight away in future.
    const auto jobs = it->second->jobs;
    for (const auto job : jobs)
        queue.cancel(job);
}

void TrackLoader::cancelAll()
{
    std::vector<LoadId> ids;
    for (const auto& [id, load] : loads)
        ids.push_back(id);
    for (const auto id : ids)
        cancel(id);
}

void TrackLoader::jobFinished(LoadId id, size_t fileIndex, const juce::Result& result)
{
    const auto it = loads.find(id);
    if (it == loads.end())
        return;
    auto& load = *it->second;
    load.results[fileIndex] = result;
    if (--load.remaining > 0)
        return;

    // Every file is in: apply the load once, then forget it before calling back (which may start
    // another load).
    const auto finished = std::move(it->second);
    loads.erase(it);
    const auto outcome = apply(*finished);
    if (finished->onDone)
        finished->onDone(outcome);
}

TrackLoader::Outcome TrackLoader::apply(const Load& load)
{
    Outcome outcome;
    if (load.cancelled)
    {
        outcome.cancelled = true;
        return outcome;
    }

    const auto& request = load.request;
    std::vector<size_t> ready; // files that decoded, in order
    for (size_t i = 0; i < load.results.size(); ++i)
    {
        if (load.results[i].wasOk() && load.decoded[i] != nullptr && load.decoded[i]->audio != nullptr)
            ready.push_back(i);
        else if (!core::Job::isCancelledResult(load.results[i]))
            outcome.errors.add(load.results[i].getErrorMessage());
    }
    if (ready.empty())
        return outcome;

    const auto fileAt = [&](size_t i) { return request.files[static_cast<int>(i)]; };

    size_t next = 0;
    const bool newEdit = request.newEdit && edit.getTracks().empty();
    if (newEdit)
    {
        const auto file = fileAt(ready.front());
        engine.loadDecodedSource(file, *load.decoded[ready.front()]);
        outcome.startedNewEdit = true;
        outcome.newEditState = edit.getProjectState();
        if (!edit.getTracks().empty())
        {
            outcome.tracks.add(edit.getTracks().front().id);
            outcome.files.add(file);
        }
        next = 1;
    }
    if (next >= ready.size())
        return outcome;

    // The edit may have changed while the files decoded: check the target again.
    const auto numTracks = static_cast<int>(edit.getTracks().size());
    auto index = newEdit ? numTracks : juce::jlimit(0, numTracks, request.insertIndex.value_or(numTracks));
    std::optional<juce::Uuid> intoTrack;
    if (!newEdit && request.intoTrack)
        if (const auto* track = edit.findTrack(*request.intoTrack); track != nullptr && track->clips.empty())
            intoTrack = track->id;
    const auto downbeat = newEdit ? std::nullopt : request.downbeatAtBeats;

    edit.beginGesture(ready.size() - next == 1 ? "Add Track" : "Add Tracks");
    for (; next < ready.size(); ++next)
    {
        const auto i = ready[next];
        // The first file fills the empty track: it is added just above it, then merged into it, so
        // the track keeps its place, settings and id.
        const auto fillIndex = intoTrack && next == 0 ? edit.indexOfTrack(*intoTrack) : std::nullopt;
        if (fillIndex)
            index = *fillIndex;

        auto trackId = engine.addDecodedTrack(fileAt(i), *load.decoded[i], downbeat, index);
        if (fillIndex)
        {
            edit.mergeTrackInto(trackId, *intoTrack);
            trackId = *intoTrack;
        }
        outcome.tracks.add(trackId);
        outcome.files.add(fileAt(i));
        ++index;
    }
    edit.endGesture();
    return outcome;
}

} // namespace gedit::engine
