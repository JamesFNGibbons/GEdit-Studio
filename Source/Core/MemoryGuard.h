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

#include <juce_core/juce_core.h>

#include <cstdint>
#include <functional>
#include <optional>

namespace gedit::core
{

/** Stops heavy work (loading a large model, the next chunk of a separation) before it pushes the
    computer into swap. check() asks the system how much memory could be handed to the app without
    swapping and fails cleanly when that falls below a threshold (1.5 GB by default).

    "Available" on macOS is what Activity Monitor counts as free or reclaimable without swapping:
    free and speculative pages, file-backed (cached) pages and purgeable pages (host_statistics64).
    Elsewhere it is unknown, and check() always passes.

    The probe and threshold are process-wide so tests can inject a fake probe (ScopedOverride) or
    switch the guard off (setEnabled(false)) for runs that must not depend on the machine's load.

    Threads: every function may be called from any thread except the audio thread (check() makes a
    system call and takes a lock). */
class MemoryGuard
{
public:
    /** Bytes of memory the app could still use without swapping, or nullopt if unknown. */
    using Probe = std::function<std::optional<std::int64_t>()>;

    /** The default threshold: 1.5 GB. */
    static constexpr std::int64_t defaultThresholdBytes = std::int64_t{1536} * 1024 * 1024;

    /** The message check() fails with. */
    static juce::String getLowMemoryMessage();

    /** Ok, or a failure with getLowMemoryMessage() when the guard is enabled and the probe reports
        less than the threshold. An unknown amount passes. */
    static juce::Result check();

    /** What the current probe reports (the system's figure unless overridden). */
    static std::optional<std::int64_t> getAvailableBytes();

    /** The system's own figure, ignoring any override: see the class comment. */
    static std::optional<std::int64_t> querySystemAvailableBytes();

    /** This process's memory footprint in bytes, as Activity Monitor's "Memory" column and the
        system's memory-pressure accounting count it (macOS: task_info TASK_VM_INFO phys_footprint,
        which includes GPU memory on Apple Silicon's unified memory). nullopt where unknown. */
    static std::optional<std::int64_t> queryProcessFootprintBytes();

    /** Turns the guard on (the default) or off for the whole process. Tests switch it off so their
        results don't depend on the machine's load. */
    static void setEnabled(bool shouldBeEnabled);

    /** True if check() can fail. */
    static bool isEnabled();

    /** For tests: while it lives, the guard is enabled and uses `probe` and `thresholdBytes`; the
        previous state comes back when it is destroyed. Don't nest them across threads. */
    class ScopedOverride
    {
    public:
        explicit ScopedOverride(Probe probe, std::int64_t thresholdBytes = defaultThresholdBytes);
        ~ScopedOverride();

    private:
        bool previousEnabled = true;
        Probe previousProbe;
        std::int64_t previousThreshold = defaultThresholdBytes;

        JUCE_DECLARE_NON_COPYABLE(ScopedOverride)
    };

    MemoryGuard() = delete;
};

} // namespace gedit::core
