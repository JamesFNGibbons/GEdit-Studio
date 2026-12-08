/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace gedit::core
{

/** A single-producer ring of the most recent samples of a signal, for meters and analysers that look
    at the latest few thousand samples (the Master tab's spectrum analyser).

    The producer (normally the audio thread) only copies samples in: no allocation, locks or waiting.
    A reader on another thread copies out the newest samples whenever it likes. Every sample slot is an
    atomic, so there is no data race, and two sequence numbers work like a seqlock: the producer raises
    `claimed` before it overwrites anything and `published` after, so a reader can tell when the
    producer lapped the region it was copying (a torn read) and try again on its next frame.

    Construct off the audio thread (it allocates). push() from one thread at a time; readLatest() and
    the getters from any thread. */
class SampleRing
{
public:
    /** A ring of `minimumCapacity` samples, rounded up to a power of two (at least 2). Allocates. */
    explicit SampleRing(int minimumCapacity)
        : capacity(roundUpToPowerOfTwo(minimumCapacity)),
          mask(static_cast<std::uint64_t>(capacity) - 1u),
          slots(std::make_unique<std::atomic<float>[]>(static_cast<std::size_t>(capacity)))
    {
        for (std::size_t i = 0; i < static_cast<std::size_t>(capacity); ++i)
            slots[i].store(0.0f, std::memory_order_relaxed);
    }

    SampleRing(const SampleRing&) = delete;
    SampleRing& operator=(const SampleRing&) = delete;

    /** How many samples the ring holds. Any thread. */
    int getCapacity() const noexcept { return capacity; }

    /** How many samples have been pushed since construction (or clear()). Any thread. */
    std::uint64_t getWriteCount() const noexcept { return published.load(std::memory_order_acquire); }

    /** Appends `numSamples` samples. Real-time safe. Producer thread. */
    void push(const float* samples, int numSamples) noexcept { pushMixed(samples, nullptr, numSamples); }

    /** Appends the mono mix ((a + b) / 2) of two channels; `b` may be null for `a` alone. Real-time
        safe. Producer thread. */
    void pushMixed(const float* a, const float* b, int numSamples) noexcept
    {
        if (a == nullptr || numSamples <= 0)
            return;
        const auto start = published.load(std::memory_order_relaxed);
        const auto count = static_cast<std::uint64_t>(numSamples);
        claimed.store(start + count, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release); // the claim is visible before any overwrite
        for (std::uint64_t i = 0; i < count; ++i)
        {
            const auto value = b != nullptr ? 0.5f * (a[i] + b[i]) : a[i];
            slots[static_cast<std::size_t>((start + i) & mask)].store(value, std::memory_order_relaxed);
        }
        published.store(start + count, std::memory_order_release);
    }

    /** Copies the newest `numSamples` samples, oldest first, into `destination`. Returns false (with
        `destination` partly written) if fewer have been pushed yet, if `numSamples` is more than the ring
        holds, or if the producer overwrote some of them during the copy (try again later). Lock-free and
        allocation-free. Any thread except the producer's. */
    bool readLatest(float* destination, int numSamples) const noexcept
    {
        if (destination == nullptr || numSamples <= 0 || numSamples > capacity)
            return false;
        const auto end = published.load(std::memory_order_acquire);
        const auto count = static_cast<std::uint64_t>(numSamples);
        if (end < count)
            return false;
        const auto start = end - count;
        for (std::uint64_t i = 0; i < count; ++i)
            destination[i] = slots[static_cast<std::size_t>((start + i) & mask)].load(std::memory_order_relaxed);
        // Seeing any overwritten sample above means seeing the claim made before it.
        std::atomic_thread_fence(std::memory_order_acquire);
        return claimed.load(std::memory_order_relaxed) - start <= static_cast<std::uint64_t>(capacity);
    }

    /** Forgets everything pushed (the samples read as silence). Not while the producer pushes. */
    void clear() noexcept
    {
        for (std::size_t i = 0; i < static_cast<std::size_t>(capacity); ++i)
            slots[i].store(0.0f, std::memory_order_relaxed);
        claimed.store(0, std::memory_order_relaxed);
        published.store(0, std::memory_order_release);
    }

    /** The smallest power of two that is at least `n` (and at least 2, at most 2^30). Any thread. */
    static constexpr int roundUpToPowerOfTwo(int n) noexcept
    {
        int result = 2;
        while (result < n && result < (1 << 30))
            result *= 2;
        return result;
    }

private:
    const int capacity;
    const std::uint64_t mask;
    std::unique_ptr<std::atomic<float>[]> slots;
    std::atomic<std::uint64_t> claimed{0}, published{0};
};

} // namespace gedit::core
