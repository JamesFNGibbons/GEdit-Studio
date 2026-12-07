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

#include <cstdint>

namespace gedit::test
{

/** Counts heap allocations and frees made on the calling thread while it is alive, to check that
    real-time code (the audio callback's render, effects' process) never touches the heap.

    The test runner replaces the global operator new and delete (AllocationCounter.cpp) with
    versions that count when a counter is active on the current thread, then call malloc / free.
    Only C++ allocations are seen: a direct std::malloc (e.g. juce::HeapBlock) is not counted.
    Counters don't nest. Test thread. */
class ScopedAllocationCounter
{
public:
    ScopedAllocationCounter() noexcept;
    ~ScopedAllocationCounter();

    ScopedAllocationCounter(const ScopedAllocationCounter&) = delete;
    ScopedAllocationCounter& operator=(const ScopedAllocationCounter&) = delete;

    /** Stops counting (the counts are kept), e.g. before building a test's failure message. */
    void stop() noexcept;

    /** operator new calls on this thread since construction (until stop()). */
    std::int64_t getAllocations() const noexcept;
    /** operator delete calls (of non-null pointers) on this thread since construction (until stop()). */
    std::int64_t getFrees() const noexcept;
};

} // namespace gedit::test
