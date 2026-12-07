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

#include "Engine/StemImporter.h"

#include "Engine/AudioEngine.h"

namespace gedit::engine
{

struct StemImporter::Import
{
    juce::Uuid trackId;
    std::vector<StemFile> stems;
    Callback onDone;
    std::vector<core::JobQueue::JobId> jobs;
    std::vector<std::shared_ptr<const DecodedSource>> decoded; // parallel to stems
    std::vector<juce::Result> results;                         // parallel to stems
    size_t remaining = 0;
    bool cancelled = false;
};

StemImporter::StemImporter(AudioEngine& e, model::Edit& ed, core::JobQueue& q) : engine(e), edit(ed), queue(q) {}

StemImporter::~StemImporter()
{
    alive.reset();
    for (const auto& [id, import] : imports)
        for (const auto job : import->jobs)
            queue.cancel(job);
}

void StemImporter::importStems(const juce::Uuid& trackId, std::vector<StemFile> stems, Callback onDone)
{
    if (stems.empty())
        return;

    const auto id = nextId++;
    auto entry = std::make_unique<Import>();
    entry->trackId = trackId;
    entry->stems = std::move(stems);
    entry->onDone = std::move(onDone);
    entry->remaining = entry->stems.size();
    entry->results.assign(entry->stems.size(), juce::Result::ok());
    auto& import = *entry;
    imports[id] = std::move(entry);

    for (size_t i = 0; i < import.stems.size(); ++i)
    {
        auto job = engine.createDecodeJob(import.stems[i].file);
        import.decoded.push_back(job->getResult());
        import.jobs.push_back(queue.add(std::move(job),
                                        [this, weak = std::weak_ptr<bool>(alive), id, i](const juce::Result& result)
                                        {
                                            if (!weak.expired())
                                                jobFinished(id, i, result);
                                        }));
    }
}

void StemImporter::cancelAll()
{
    for (const auto& [id, import] : imports)
    {
        import->cancelled = true;
        const auto jobs = import->jobs;
        for (const auto job : jobs)
            queue.cancel(job);
    }
}

void StemImporter::jobFinished(juce::int64 id, size_t index, const juce::Result& result)
{
    const auto it = imports.find(id);
    if (it == imports.end())
        return;
    auto& import = *it->second;
    import.results[index] = result;
    if (--import.remaining > 0)
        return;

    const auto finished = std::move(it->second);
    imports.erase(it);

    Outcome outcome;
    outcome.cancelled = finished->cancelled;
    if (!outcome.cancelled)
    {
        std::vector<model::StemFile> ready;
        for (size_t i = 0; i < finished->stems.size(); ++i)
        {
            const auto& decoded = finished->decoded[i];
            if (finished->results[i].wasOk() && decoded != nullptr && decoded->audio != nullptr)
            {
                // The engine keeps the audio first, so the new tracks play as soon as they appear.
                engine.keepDecodedAudio(finished->stems[i].file, *decoded);
                ready.push_back({finished->stems[i].name, finished->stems[i].file, decoded->lengthSeconds});
            }
            else if (!core::Job::isCancelledResult(finished->results[i]))
            {
                outcome.errors.add(finished->results[i].getErrorMessage());
            }
        }
        if (!ready.empty())
            outcome.tracks = edit.addTracksMirroring(finished->trackId, ready);
    }
    if (finished->onDone)
        finished->onDone(outcome);
}

} // namespace gedit::engine
