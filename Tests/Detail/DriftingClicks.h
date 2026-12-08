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

#include <cstddef>
#include <vector>

namespace gedit::test
{

/** The beat times of a synthetic live drummer (issue #34): `count` clicks from `firstSeconds`, the
    tempo ramping steadily from `fromBpm` on the first beat to `toBpm` on the last. Any thread. */
inline std::vector<double> driftingClickTimes(std::size_t count = 129, double firstSeconds = 0.5,
                                              double fromBpm = 118.0, double toBpm = 122.0)
{
    std::vector<double> times;
    times.reserve(count);
    auto t = firstSeconds;
    for (std::size_t n = 0; n < count; ++n)
    {
        times.push_back(t);
        const auto progress = count > 1 ? static_cast<double>(n) / static_cast<double>(count - 1) : 0.0;
        t += 60.0 / (fromBpm + (toBpm - fromBpm) * progress);
    }
    return times;
}

} // namespace gedit::test
