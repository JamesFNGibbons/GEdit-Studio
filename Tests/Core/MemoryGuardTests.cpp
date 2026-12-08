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

#include <cstdint>
#include <optional>

namespace gedit::core
{

class MemoryGuardTests : public juce::UnitTest
{
public:
    MemoryGuardTests() : juce::UnitTest("MemoryGuard", "GEdit") {}

    void runTest() override
    {
        static constexpr std::int64_t gigabyte = std::int64_t{1024} * 1024 * 1024;

        beginTest("A low-memory probe fails the check with the user-facing message");
        {
            const MemoryGuard::ScopedOverride low([] { return std::optional<std::int64_t>(gigabyte / 2); });
            const auto result = MemoryGuard::check();
            expect(result.failed());
            expectEquals(result.getErrorMessage(), MemoryGuard::getLowMemoryMessage());
            expect(MemoryGuard::getAvailableBytes() == std::optional<std::int64_t>(gigabyte / 2));
        }

        beginTest("Plenty of memory, or an unknown amount, passes");
        {
            {
                const MemoryGuard::ScopedOverride plenty([] { return std::optional<std::int64_t>(8 * gigabyte); });
                expect(MemoryGuard::check().wasOk());
            }
            {
                const MemoryGuard::ScopedOverride unknown([] { return std::optional<std::int64_t>(); });
                expect(MemoryGuard::check().wasOk());
            }
            {
                const MemoryGuard::ScopedOverride custom([] { return std::optional<std::int64_t>(gigabyte); },
                                                         gigabyte / 4);
                expect(MemoryGuard::check().wasOk());
            }
        }

        beginTest("The override is undone when it goes, and a disabled guard always passes");
        {
            const auto wasEnabled = MemoryGuard::isEnabled();
            MemoryGuard::setEnabled(false);
            {
                const MemoryGuard::ScopedOverride low([] { return std::optional<std::int64_t>(0); });
                expect(MemoryGuard::isEnabled());
                expect(MemoryGuard::check().failed());
            }
            expect(!MemoryGuard::isEnabled());
            expect(MemoryGuard::check().wasOk());
            MemoryGuard::setEnabled(wasEnabled);
        }

#if JUCE_MAC
        beginTest("macOS reports how much memory is available");
        {
            const auto available = MemoryGuard::querySystemAvailableBytes();
            expect(available.has_value());
            if (available.has_value())
                expect(*available > 0);
        }
#endif
    }
};

static MemoryGuardTests memoryGuardTests;

} // namespace gedit::core
