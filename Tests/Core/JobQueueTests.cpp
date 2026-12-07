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

#include "Core/Jobs/JobQueue.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <optional>
#include <vector>

namespace gedit::core
{

class JobQueueTests : public juce::UnitTest
{
public:
    JobQueueTests() : juce::UnitTest("JobQueue", "GEdit") {}

    // Generous upper bounds: the tests synchronise on events and conditions, these only stop a
    // broken build from hanging forever.
    static constexpr int timeoutMs = 10000;

    /** Delivers the queue's callbacks until `condition` holds (true) or the timeout passes
        (false). The test runner has no message loop, so callbacks are dispatched explicitly; the
        short sleep only spaces out the polling, it doesn't synchronise anything. */
    static bool pumpUntil(JobQueue& queue, const std::function<bool()>& condition)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);
        for (;;)
        {
            queue.dispatchPendingCallbacks();
            if (condition())
                return true;
            if (juce::Time::getMillisecondCounter() > deadline)
                return false;
            juce::Thread::sleep(1);
        }
    }

    /** Waits (on a worker) until the job is cancelled, or the timeout passes. */
    static juce::Result waitForCancel(JobContext& context)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);
        while (!context.isCancelled() && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep(1);
        return context.isCancelled() ? Job::cancelledResult() : juce::Result::fail("not cancelled");
    }

    struct CountingListener : JobQueue::Listener
    {
        void jobQueueChanged(JobQueue&) override { ++calls; }
        int calls = 0;
    };

    void runTest() override
    {
        beginTest("Runs a job and reports its result on the message thread");
        {
            JobQueue queue;
            std::optional<juce::Result> result;
            bool onMessageThread = false;
            std::atomic<bool> ranOnMessageThread{true};

            queue.add(Job::fromFunction("ok",
                                        [&](JobContext&)
                                        {
                                            ranOnMessageThread = juce::MessageManager::existsAndIsCurrentThread();
                                            return juce::Result::ok();
                                        }),
                      [&](const juce::Result& r)
                      {
                          onMessageThread = juce::MessageManager::existsAndIsCurrentThread();
                          result = r;
                      });

            expect(!queue.isIdle());
            expect(pumpUntil(queue, [&] { return result.has_value(); }));
            expect(result.has_value() && result->wasOk());
            expect(onMessageThread);
            expect(!ranOnMessageThread.load());
            expect(queue.isIdle());
        }

        beginTest("Failures are passed through unchanged");
        {
            JobQueue queue;
            std::optional<juce::Result> result;
            queue.add(Job::fromFunction("fail", [](JobContext&) { return juce::Result::fail("Disk full."); }),
                      [&](const juce::Result& r) { result = r; });
            expect(pumpUntil(queue, [&] { return result.has_value(); }));
            expectEquals(result->getErrorMessage(), juce::String("Disk full."));
            expect(!Job::isCancelledResult(*result));
        }

        beginTest("Progress and status reach the message thread, before completion");
        {
            JobQueue queue;
            juce::WaitableEvent step;
            std::vector<double> reported;
            juce::String lastStatus;
            bool completed = false;
            bool progressAfterCompletion = false;

            queue.add(
                Job::fromFunction("progress",
                                  [&](JobContext& c)
                                  {
                                      c.setStatus("first half");
                                      c.setProgress(0.25);
                                      step.wait(timeoutMs);
                                      c.setProgress(0.5);
                                      step.wait(timeoutMs);
                                      c.setStatus("done");
                                      c.setProgress(1.0);
                                      return juce::Result::ok();
                                  }),
                [&](const juce::Result&) { completed = true; },
                [&](double p, const juce::String& s)
                {
                    progressAfterCompletion = progressAfterCompletion || completed;
                    reported.push_back(p);
                    lastStatus = s;
                });

            expect(
                pumpUntil(queue, [&] { return !reported.empty() && juce::approximatelyEqual(reported.back(), 0.25); }));
            expectEquals(lastStatus, juce::String("first half"));
            expect(!completed);

            const auto jobs = queue.getJobs();
            expectEquals(static_cast<int>(jobs.size()), 1);
            expect(jobs[0].state == JobQueue::JobState::running);
            expectWithinAbsoluteError(jobs[0].progress, 0.25, 1.0e-12);

            step.signal();
            expect(pumpUntil(queue, [&] { return juce::approximatelyEqual(reported.back(), 0.5); }));
            step.signal();
            expect(pumpUntil(queue, [&] { return completed; }));

            expectWithinAbsoluteError(reported.back(), 1.0, 1.0e-12);
            expectEquals(lastStatus, juce::String("done"));
            expect(!progressAfterCompletion);
            expect(std::is_sorted(reported.begin(), reported.end()));
        }

        beginTest("One worker runs and completes jobs in the order they were added");
        {
            JobQueue queue(1);
            juce::CriticalSection lock;
            std::vector<int> runOrder, completionOrder;

            for (int i = 0; i < 6; ++i)
                queue.add(Job::fromFunction("job " + juce::String(i),
                                            [&, i](JobContext&)
                                            {
                                                const juce::ScopedLock sl(lock);
                                                runOrder.push_back(i);
                                                return juce::Result::ok();
                                            }),
                          [&, i](const juce::Result&) { completionOrder.push_back(i); });

            expect(pumpUntil(queue, [&] { return completionOrder.size() == 6; }));
            expect(runOrder == std::vector<int>{0, 1, 2, 3, 4, 5});
            expect(completionOrder == std::vector<int>{0, 1, 2, 3, 4, 5});
        }

        beginTest("Several workers run jobs at the same time");
        {
            JobQueue queue(2);
            expectEquals(queue.getNumWorkers(), 2);
            juce::WaitableEvent aStarted, bStarted;
            int completed = 0;
            std::atomic<bool> bothRan{true};

            queue.add(Job::fromFunction("a",
                                        [&](JobContext&)
                                        {
                                            aStarted.signal();
                                            bothRan = bothRan && bStarted.wait(timeoutMs);
                                            return juce::Result::ok();
                                        }),
                      [&](const juce::Result&) { ++completed; });
            queue.add(Job::fromFunction("b",
                                        [&](JobContext&)
                                        {
                                            bStarted.signal();
                                            bothRan = bothRan && aStarted.wait(timeoutMs);
                                            return juce::Result::ok();
                                        }),
                      [&](const juce::Result&) { ++completed; });

            expect(pumpUntil(queue, [&] { return completed == 2; }));
            expect(bothRan.load());
        }

        beginTest("Cancelling a running job stops it promptly");
        {
            JobQueue queue;
            juce::WaitableEvent started;
            std::optional<juce::Result> result;
            const auto id = queue.add(Job::fromFunction("spin",
                                                        [&](JobContext& c)
                                                        {
                                                            started.signal();
                                                            return waitForCancel(c);
                                                        }),
                                      [&](const juce::Result& r) { result = r; });

            expect(started.wait(timeoutMs));
            expect(queue.isActive(id));
            queue.cancel(id);
            expect(queue.getJobs()[0].cancelling);
            expect(pumpUntil(queue, [&] { return result.has_value(); }));
            expect(Job::isCancelledResult(*result));
            expect(!queue.isActive(id));
        }

        beginTest("Any failure after a cancel is reported as a cancellation");
        {
            JobQueue queue;
            juce::WaitableEvent started;
            std::optional<juce::Result> result;
            const auto id = queue.add(Job::fromFunction("spin",
                                                        [&](JobContext& c)
                                                        {
                                                            started.signal();
                                                            waitForCancel(c);
                                                            return juce::Result::fail("Decoding stopped.");
                                                        }),
                                      [&](const juce::Result& r) { result = r; });
            expect(started.wait(timeoutMs));
            queue.cancel(id);
            expect(pumpUntil(queue, [&] { return result.has_value(); }));
            expect(Job::isCancelledResult(*result));
        }

        beginTest("Cancelling a queued job completes it at once, without running it");
        {
            JobQueue queue(1);
            juce::WaitableEvent release, started;
            std::optional<juce::Result> first, second;
            std::atomic<bool> secondRan{false};

            queue.add(Job::fromFunction("blocker",
                                        [&](JobContext&)
                                        {
                                            started.signal();
                                            release.wait(timeoutMs);
                                            return juce::Result::ok();
                                        }),
                      [&](const juce::Result& r) { first = r; });
            const auto queued = queue.add(Job::fromFunction("queued",
                                                            [&](JobContext&)
                                                            {
                                                                secondRan = true;
                                                                return juce::Result::ok();
                                                            }),
                                          [&](const juce::Result& r) { second = r; });

            expect(started.wait(timeoutMs));
            auto jobs = queue.getJobs();
            expectEquals(static_cast<int>(jobs.size()), 2);
            expect(jobs[1].state == JobQueue::JobState::queued);

            queue.cancel(queued);
            expect(pumpUntil(queue, [&] { return second.has_value(); }));
            expect(Job::isCancelledResult(*second));
            expect(!first.has_value()); // the blocker is still running

            release.signal();
            expect(pumpUntil(queue, [&] { return first.has_value(); }));
            expect(first->wasOk());
            expect(!secondRan.load());
        }

        beginTest("cancelAll cancels running and queued jobs");
        {
            JobQueue queue(1);
            juce::WaitableEvent started;
            int cancelled = 0;
            queue.add(Job::fromFunction("spin",
                                        [&](JobContext& c)
                                        {
                                            started.signal();
                                            return waitForCancel(c);
                                        }),
                      [&](const juce::Result& r) { cancelled += Job::isCancelledResult(r) ? 1 : 0; });
            queue.add(Job::fromFunction("queued", [](JobContext&) { return juce::Result::ok(); }),
                      [&](const juce::Result& r) { cancelled += Job::isCancelledResult(r) ? 1 : 0; });

            expect(started.wait(timeoutMs));
            queue.cancelAll();
            expect(pumpUntil(queue, [&] { return queue.isIdle(); }));
            expectEquals(cancelled, 2);
        }

        beginTest("Listeners hear about added, running and finished jobs");
        {
            JobQueue queue;
            CountingListener listener;
            queue.addListener(&listener);
            juce::WaitableEvent release;
            bool completed = false;

            queue.add(Job::fromFunction("Export Audio",
                                        [&](JobContext&)
                                        {
                                            release.wait(timeoutMs);
                                            return juce::Result::ok();
                                        }),
                      [&](const juce::Result&) { completed = true; });

            expect(pumpUntil(queue, [&] { return listener.calls > 0; }));
            auto jobs = queue.getJobs();
            expectEquals(static_cast<int>(jobs.size()), 1);
            expectEquals(jobs[0].name, juce::String("Export Audio"));

            const auto before = listener.calls;
            release.signal();
            expect(pumpUntil(queue, [&] { return completed; }));
            expect(listener.calls > before);
            expect(queue.getJobs().empty());
            queue.removeListener(&listener);
        }

        beginTest("Destroying the queue cancels jobs and makes no callbacks");
        {
            juce::WaitableEvent started;
            std::atomic<bool> sawCancel{false};
            bool called = false;
            {
                JobQueue queue;
                queue.add(Job::fromFunction("spin",
                                            [&](JobContext& c)
                                            {
                                                started.signal();
                                                const auto r = waitForCancel(c);
                                                sawCancel = c.isCancelled();
                                                return r;
                                            }),
                          [&](const juce::Result&) { called = true; });
                expect(started.wait(timeoutMs));
            }
            expect(sawCancel.load());
            expect(!called);
        }

        beginTest("JobContext works without a queue");
        {
            int updates = 0;
            JobContext context([&] { ++updates; });
            context.setProgress(2.0);
            expectEquals(context.getProgress(), 1.0);
            context.setStatus("x");
            context.cancel();
            expect(context.isCancelled() && context.getCancelFlag().load());
            expectEquals(updates, 3);
        }
    }
};

static JobQueueTests jobQueueTests;

} // namespace gedit::core
