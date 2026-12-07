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

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>

namespace gedit::core
{

/** The channel between a running Job and whoever runs it: the job writes progress and a status
    line and polls for cancellation; the runner reads them and can request cancellation.

    JobQueue creates one per job. A job can also be run directly (e.g. in a test) with a
    default-constructed context. Every method may be called from any thread. */
class JobContext
{
public:
    /** `onUpdate`, if set, is called (on the calling thread) whenever progress or status changes,
        and when cancellation is requested. It must be cheap and thread-safe. Any thread. */
    explicit JobContext(std::function<void()> onUpdate = {}) : updateCallback(std::move(onUpdate)) {}

    /** Sets progress as a proportion 0..1 (clamped). Any thread (normally the job's worker). */
    void setProgress(double proportion) noexcept
    {
        progress.store(juce::jlimit(0.0, 1.0, proportion));
        notify();
    }

    /** The last progress set, 0..1. Any thread. */
    double getProgress() const noexcept { return progress.load(); }

    /** Sets a short, user-readable line describing the current step ("Rendering..."). Any thread. */
    void setStatus(const juce::String& newStatus)
    {
        {
            const juce::SpinLock::ScopedLockType sl(statusLock);
            status = newStatus;
        }
        notify();
    }

    /** The last status set. Any thread. */
    juce::String getStatus() const
    {
        const juce::SpinLock::ScopedLockType sl(statusLock);
        return status;
    }

    /** Asks the job to stop. The job sees it through isCancelled() / getCancelFlag(). Any thread. */
    void cancel() noexcept
    {
        cancelled.store(true);
        notify();
    }

    /** True once cancel() has been called. Jobs should poll this often (every few ms of work)
        and return Job::cancelledResult() when it's set. Any thread. */
    bool isCancelled() const noexcept { return cancelled.load(); }

    /** The underlying flag, for APIs that poll one themselves (e.g. io::AudioDecoder::decode).
        Any thread. */
    const std::atomic<bool>& getCancelFlag() const noexcept { return cancelled; }

private:
    void notify() const
    {
        if (updateCallback)
            updateCallback();
    }

    std::atomic<double> progress{0.0};
    std::atomic<bool> cancelled{false};
    mutable juce::SpinLock statusLock;
    juce::String status;
    std::function<void()> updateCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JobContext)
};

/** A unit of heavy work (exporting, analysing, decoding) to run off the message and audio threads,
    usually through a JobQueue.

    Subclass it and implement run(), or wrap a function with Job::fromFunction(). run() is called
    once, on a worker thread; everything it needs should be captured when the job is created (an
    immutable snapshot, file paths, settings), so it never touches message-thread state.

    Owned by the JobQueue it is added to, which deletes it on the message thread after its
    completion callback has run. */
class Job
{
public:
    /** `name` is shown to the user (e.g. in a status bar): "Export Audio". Any thread. */
    explicit Job(juce::String name) : jobName(std::move(name)) {}
    virtual ~Job() = default;

    /** The user-visible name given to the constructor. Any thread. */
    const juce::String& getName() const noexcept { return jobName; }

    /** Does the work. Report progress through `context` and return promptly with
        cancelledResult() once context.isCancelled() is true. Return a failure with a message a
        user can understand if the work fails. Worker thread (never the message or audio thread). */
    virtual juce::Result run(JobContext& context) = 0;

    /** The Result a cancelled job completes with. Any thread. */
    static juce::Result cancelledResult() { return juce::Result::fail(cancelledMessage()); }

    /** True if `result` is cancelledResult(). Any thread. */
    static bool isCancelledResult(const juce::Result& result)
    {
        return result.failed() && result.getErrorMessage() == cancelledMessage();
    }

    /** A Job that calls `function`. Any thread. */
    static std::unique_ptr<Job> fromFunction(juce::String name, std::function<juce::Result(JobContext&)> function);

private:
    static juce::String cancelledMessage() { return "Cancelled."; }

    juce::String jobName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Job)
};

/** The Job returned by Job::fromFunction(). */
class FunctionJob : public Job
{
public:
    /** Any thread. */
    FunctionJob(juce::String name, std::function<juce::Result(JobContext&)> fn)
        : Job(std::move(name)),
          function(std::move(fn))
    {
    }

    /** Calls the function. Worker thread. */
    juce::Result run(JobContext& context) override { return function ? function(context) : juce::Result::ok(); }

private:
    std::function<juce::Result(JobContext&)> function;
};

inline std::unique_ptr<Job> Job::fromFunction(juce::String name, std::function<juce::Result(JobContext&)> function)
{
    return std::make_unique<FunctionJob>(std::move(name), std::move(function));
}

} // namespace gedit::core
