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

#include <juce_events/juce_events.h>

#include <functional>
#include <memory>
#include <vector>

namespace gedit::core
{

/** The app's one shared way to run heavy work (export, analysis, decoding) in the background.

    Jobs run on a pool of worker threads, started in the order they were added (with one worker
    they also finish in that order). Everything the outside world sees happens on the message
    thread: progress callbacks, the completion callback with the job's Result, and listener
    notifications for a status-bar style "jobs running" indicator. Progress updates are coalesced,
    so a job may call JobContext::setProgress as often as it likes.

    Cancelling a running job sets its JobContext's cancel flag; the job is expected to notice and
    return promptly. Cancelling a job that hasn't started removes it straight away. Either way the
    completion callback still runs, with Job::cancelledResult() (unless the job had already
    finished successfully).

    Owned by the app (one instance, passed by reference to whoever starts jobs). Destroying it
    cancels every job and waits for the running ones to return; no callbacks are made after (or
    during) destruction.

    All public methods: message thread only. */
class JobQueue : private juce::AsyncUpdater
{
public:
    /** Identifies a job added to this queue. Never reused. */
    using JobId = juce::int64;

    /** Called on the message thread when a job finishes, fails or is cancelled. */
    using CompletionCallback = std::function<void(const juce::Result&)>;

    /** Called on the message thread when a job's progress (0..1) or status line changes. */
    using ProgressCallback = std::function<void(double progress, const juce::String& status)>;

    enum class JobState
    {
        queued, ///< waiting for a free worker
        running
    };

    /** A snapshot of one unfinished job, for UI. */
    struct JobInfo
    {
        JobId id = 0;
        juce::String name;
        JobState state = JobState::queued;
        double progress = 0.0;
        juce::String status;
        bool cancelling = false; ///< cancel() was called but the job hasn't returned yet
    };

    /** Hears about jobs being added, progressing and finishing (e.g. a status-bar indicator).
        Callbacks arrive on the message thread; query getJobs() for the details. */
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void jobQueueChanged(JobQueue& queue) = 0;
    };

    /** Starts `numWorkers` worker threads (at least one). Message thread. */
    explicit JobQueue(int numWorkers = 1);

    /** Cancels all jobs and waits for running ones to return. Message thread. */
    ~JobQueue() override;

    /** Queues `job` and returns its id. `onComplete` and `onProgress` are optional and always
        called asynchronously, on the message thread; every progress callback for a job comes
        before its completion callback. Message thread. */
    JobId add(std::unique_ptr<Job> job, CompletionCallback onComplete = {}, ProgressCallback onProgress = {});

    /** Asks a job to stop (see the class notes). Unknown or finished ids are ignored.
        Message thread. */
    void cancel(JobId id);

    /** cancel() for every unfinished job. Message thread. */
    void cancelAll();

    /** Unfinished jobs (queued or running), in the order they were added. Message thread. */
    std::vector<JobInfo> getJobs() const;

    /** True if `id` has not finished (or has finished but its completion callback hasn't run yet).
        Message thread. */
    bool isActive(JobId id) const;

    /** True when no job is queued, running or waiting for its completion callback.
        Message thread. */
    bool isIdle() const noexcept { return entries.empty(); }

    /** Delivers any pending progress, completion and listener callbacks now, instead of waiting
        for the message loop to get to them. Not needed in normal use; tests and command-line
        tools without a running message loop call it to drive the queue. Message thread. */
    void dispatchPendingCallbacks() { handleUpdateNowIfNeeded(); }

    /** The number of worker threads. Message thread. */
    int getNumWorkers() const noexcept { return numWorkerThreads; }

    /** Message thread. */
    void addListener(Listener* listener) { listeners.add(listener); }
    /** Message thread. */
    void removeListener(Listener* listener) { listeners.remove(listener); }

private:
    struct Entry;
    class Worker;

    void handleAsyncUpdate() override;
    void markFinished(const std::shared_ptr<Entry>& entry, const juce::Result& result);
    std::shared_ptr<Entry> find(JobId id) const;

    const int numWorkerThreads;
    JobId nextId = 1;
    std::vector<std::shared_ptr<Entry>> entries; // message thread only, in the order added

    juce::CriticalSection finishedLock;
    std::vector<std::shared_ptr<Entry>> finished; // guarded by finishedLock, in the order they finished

    juce::ListenerList<Listener> listeners;
    bool destroying = false;

    // Last member: destroyed (and its threads stopped) first.
    std::unique_ptr<juce::ThreadPool> pool;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JobQueue)
};

} // namespace gedit::core
