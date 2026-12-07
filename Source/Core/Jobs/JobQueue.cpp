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

#include "JobQueue.h"

#include <algorithm>
#include <atomic>

namespace gedit::core
{

namespace
{
enum EntryState : int
{
    stateQueued,
    stateRunning,
    stateFinished
};

// How long the destructor waits for running jobs to notice cancellation before giving up on them.
constexpr int shutdownTimeoutMs = 10000;
} // namespace

// =============================================================================================
struct JobQueue::Entry
{
    Entry(JobId i, std::unique_ptr<Job> j, std::function<void()> onUpdate)
        : id(i),
          job(std::move(j)),
          context(std::move(onUpdate))
    {
    }

    const JobId id;
    std::unique_ptr<Job> job;
    JobContext context;
    CompletionCallback onComplete;
    ProgressCallback onProgress;

    std::atomic<int> state{stateQueued};
    juce::Result result = juce::Result::ok(); // written before the entry is put on `finished`

    // Message thread only: what the progress callback was last told.
    double reportedProgress = -1.0;
    juce::String reportedStatus;
    int reportedState = -1;
};

// =============================================================================================
/** The pool's view of one entry. Owned (and deleted) by the pool. */
class JobQueue::Worker : public juce::ThreadPoolJob
{
public:
    Worker(JobQueue& q, std::shared_ptr<Entry> e)
        : juce::ThreadPoolJob(e->job->getName()),
          queue(q),
          entry(std::move(e))
    {
    }

    JobStatus runJob() override
    {
        int expected = stateQueued;
        if (!entry->state.compare_exchange_strong(expected, stateRunning))
            return jobHasFinished; // cancelled before it started: already reported

        queue.triggerAsyncUpdate(); // queued -> running

        auto result = entry->context.isCancelled() ? Job::cancelledResult() : entry->job->run(entry->context);

        // A job that noticed the cancel flag may fail with its own message (e.g. the decoder's);
        // report every failure after a cancel as a cancellation, so callers can tell them apart.
        if (entry->context.isCancelled() && result.failed())
            result = Job::cancelledResult();

        queue.markFinished(entry, result);
        return jobHasFinished;
    }

private:
    JobQueue& queue;
    std::shared_ptr<Entry> entry;
};

// =============================================================================================
JobQueue::JobQueue(int numWorkers) : numWorkerThreads(juce::jmax(1, numWorkers))
{
    pool = std::make_unique<juce::ThreadPool>(juce::ThreadPoolOptions{}
                                                  .withThreadName("GEdit jobs")
                                                  .withNumberOfThreads(numWorkerThreads)
                                                  .withDesiredThreadPriority(juce::Thread::Priority::normal));
}

JobQueue::~JobQueue()
{
    destroying = true;
    for (auto& e : entries)
        e->context.cancel();

    pool->removeAllJobs(true, shutdownTimeoutMs);
    pool.reset();
    cancelPendingUpdate();
}

JobQueue::JobId JobQueue::add(std::unique_ptr<Job> job, CompletionCallback onComplete, ProgressCallback onProgress)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    jassert(job != nullptr);
    if (job == nullptr)
        return 0;

    const auto id = nextId++;
    auto entry = std::make_shared<Entry>(id, std::move(job), [this] { triggerAsyncUpdate(); });
    entry->onComplete = std::move(onComplete);
    entry->onProgress = std::move(onProgress);
    entries.push_back(entry);

    pool->addJob(new Worker(*this, entry), true); // the pool owns and deletes the Worker
    triggerAsyncUpdate();                         // tell listeners about the new job
    return id;
}

void JobQueue::cancel(JobId id)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    auto entry = find(id);
    if (entry == nullptr)
        return;

    entry->context.cancel();

    // Not started yet: finish it now rather than waiting for a worker to come free.
    int expected = stateQueued;
    if (entry->state.compare_exchange_strong(expected, stateRunning))
        markFinished(entry, Job::cancelledResult());
}

void JobQueue::cancelAll()
{
    const auto copy = entries;
    for (const auto& e : copy)
        cancel(e->id);
}

std::vector<JobQueue::JobInfo> JobQueue::getJobs() const
{
    std::vector<JobInfo> infos;
    for (const auto& e : entries)
    {
        const auto state = e->state.load();
        if (state == stateFinished)
            continue;

        JobInfo info;
        info.id = e->id;
        info.name = e->job != nullptr ? e->job->getName() : juce::String();
        info.state = state == stateRunning ? JobState::running : JobState::queued;
        info.progress = e->context.getProgress();
        info.status = e->context.getStatus();
        info.cancelling = e->context.isCancelled();
        infos.push_back(std::move(info));
    }
    return infos;
}

bool JobQueue::isActive(JobId id) const { return find(id) != nullptr; }

std::shared_ptr<JobQueue::Entry> JobQueue::find(JobId id) const
{
    const auto it = std::find_if(entries.begin(), entries.end(), [id](const auto& e) { return e->id == id; });
    return it != entries.end() ? *it : nullptr;
}

void JobQueue::markFinished(const std::shared_ptr<Entry>& entry, const juce::Result& result)
{
    {
        const juce::ScopedLock sl(finishedLock);
        entry->result = result;
        entry->state.store(stateFinished);
        finished.push_back(entry);
    }
    triggerAsyncUpdate();
}

void JobQueue::handleAsyncUpdate()
{
    if (destroying)
        return;

    // Take the finished list first, so the final progress of those jobs is reported below,
    // before their completion callbacks.
    std::vector<std::shared_ptr<Entry>> done;
    {
        const juce::ScopedLock sl(finishedLock);
        done.swap(finished);
    }

    bool changed = !done.empty();
    const auto current = entries; // callbacks may add or cancel jobs
    for (const auto& e : current)
    {
        const auto state = e->state.load();
        if (state != e->reportedState)
        {
            e->reportedState = state;
            changed = true;
        }

        const auto progress = e->context.getProgress();
        auto status = e->context.getStatus();
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
        const bool progressed = progress != e->reportedProgress || status != e->reportedStatus;
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        if (!progressed)
            continue;

        e->reportedProgress = progress;
        e->reportedStatus = status;
        changed = true;
        if (e->onProgress)
            e->onProgress(progress, status);
    }

    for (const auto& e : done)
    {
        entries.erase(std::remove(entries.begin(), entries.end(), e), entries.end());
        e->job.reset(); // jobs are deleted on the message thread

        if (e->onComplete)
            e->onComplete(e->result);
    }

    if (changed)
        listeners.call([this](Listener& l) { l.jobQueueChanged(*this); });
}

} // namespace gedit::core
