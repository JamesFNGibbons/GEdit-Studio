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

#include "Core/MemoryGuard.h"

#include <mutex>
#include <utility>

#if defined(__APPLE__)
    #include <mach/mach.h>
    #include <mach/mach_host.h>
#endif

namespace gedit::core
{

namespace
{
/** The guard's process-wide state. */
struct GuardState
{
    std::mutex mutex;
    bool enabled = true;
    MemoryGuard::Probe probe; // empty: the system's figure
    std::int64_t threshold = MemoryGuard::defaultThresholdBytes;
};

GuardState& getState()
{
    static GuardState state;
    return state;
}
} // namespace

juce::String MemoryGuard::getLowMemoryMessage()
{
    return "Not enough free memory to separate stems right now. Close other apps or try Fast.";
}

std::optional<std::int64_t> MemoryGuard::querySystemAvailableBytes()
{
#if defined(__APPLE__)
    static const mach_port_t host = mach_host_self();

    vm_size_t pageSize = 0;
    if (host_page_size(host, &pageSize) != KERN_SUCCESS || pageSize == 0)
        return std::nullopt;

    vm_statistics64_data_t stats{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&stats), &count) != KERN_SUCCESS)
        return std::nullopt;

    // Free (including speculative read-ahead), file-backed cache and purgeable pages: what macOS can
    // hand out without compressing or swapping anything.
    const auto pages = static_cast<std::int64_t>(stats.free_count) + static_cast<std::int64_t>(stats.speculative_count) +
                       static_cast<std::int64_t>(stats.external_page_count) +
                       static_cast<std::int64_t>(stats.purgeable_count);
    return pages * static_cast<std::int64_t>(pageSize);
#else
    return std::nullopt;
#endif
}

std::optional<std::int64_t> MemoryGuard::queryProcessFootprintBytes()
{
#if defined(__APPLE__)
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS)
        return std::nullopt;
    return static_cast<std::int64_t>(info.phys_footprint);
#else
    return std::nullopt;
#endif
}

std::optional<std::int64_t> MemoryGuard::getAvailableBytes()
{
    Probe probe;
    {
        auto& state = getState();
        const std::lock_guard lock(state.mutex);
        probe = state.probe;
    }
    return probe ? probe() : querySystemAvailableBytes();
}

juce::Result MemoryGuard::check()
{
    Probe probe;
    std::int64_t threshold = defaultThresholdBytes;
    {
        auto& state = getState();
        const std::lock_guard lock(state.mutex);
        if (!state.enabled)
            return juce::Result::ok();
        probe = state.probe;
        threshold = state.threshold;
    }

    const auto available = probe ? probe() : querySystemAvailableBytes();
    if (available.has_value() && *available < threshold)
        return juce::Result::fail(getLowMemoryMessage());
    return juce::Result::ok();
}

void MemoryGuard::setEnabled(bool shouldBeEnabled)
{
    auto& state = getState();
    const std::lock_guard lock(state.mutex);
    state.enabled = shouldBeEnabled;
}

bool MemoryGuard::isEnabled()
{
    auto& state = getState();
    const std::lock_guard lock(state.mutex);
    return state.enabled;
}

MemoryGuard::ScopedOverride::ScopedOverride(Probe probe, std::int64_t thresholdBytes)
{
    auto& state = getState();
    const std::lock_guard lock(state.mutex);
    previousEnabled = state.enabled;
    previousProbe = std::move(state.probe);
    previousThreshold = state.threshold;
    state.enabled = true;
    state.probe = std::move(probe);
    state.threshold = thresholdBytes;
}

MemoryGuard::ScopedOverride::~ScopedOverride()
{
    auto& state = getState();
    const std::lock_guard lock(state.mutex);
    state.enabled = previousEnabled;
    state.probe = std::move(previousProbe);
    state.threshold = previousThreshold;
}

} // namespace gedit::core
