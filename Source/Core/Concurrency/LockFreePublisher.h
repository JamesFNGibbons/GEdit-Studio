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

#include <algorithm>
#include <memory>
#include <vector>

namespace gedit::core
{

/** Hands immutable objects from the message thread to a real-time thread without blocking it.

    The message thread publishes under a SpinLock; the real-time thread only ever try-locks it, so
    it never waits (if the lock is busy it keeps the object it already has and picks up the new one
    on its next call). Every published object is also kept in a release pool owned by the message
    thread, so the real-time thread never drops the last reference: objects are freed by collect()
    on the message thread once nobody else holds them.

    Typical use: publish() after each model change, fetch() at the top of every audio callback,
    collect() from a message-thread timer. */
template <typename T>
class LockFreePublisher
{
public:
    /** Make `object` the latest version. Message thread only. */
    void publish(std::shared_ptr<const T> object)
    {
        pool.push_back(object);
        const juce::SpinLock::ScopedLockType sl(lock);
        pending = std::move(object);
    }

    /** Free published objects nobody holds any more. Message thread only. */
    void collect()
    {
        pool.erase(std::remove_if(pool.begin(), pool.end(), [](const auto& p) { return p.use_count() <= 1; }),
                   pool.end());
    }

    /** Refresh `current` if a newer object is available and the lock is free.
        Real-time safe: never blocks, allocates or frees. Audio thread. */
    void fetch(std::shared_ptr<const T>& current) noexcept
    {
        const juce::SpinLock::ScopedTryLockType sl(lock);
        if (sl.isLocked() && current != pending)
            current = pending;
    }

    /** Number of objects still held for release. Message thread only. */
    size_t getPoolSize() const noexcept { return pool.size(); }

private:
    juce::SpinLock lock;
    std::shared_ptr<const T> pending;
    std::vector<std::shared_ptr<const T>> pool;
};

} // namespace gedit::core
