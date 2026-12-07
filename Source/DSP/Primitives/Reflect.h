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

namespace gedit::dsp
{

/** Maps any index onto [0, length) by reflecting at the ends without repeating the edge sample, the
    way numpy's and torch's "reflect" padding does: index -k reads sample k and index length - 1 + k
    reads sample length - 1 - k. Indices further out keep folding back and forth (torch would
    refuse those; this never fails). `length` must be at least 1 (with 1, every index maps to 0).
    Real-time safe; any thread. */
constexpr int reflectIndex(int index, int length) noexcept
{
    if (length <= 1)
        return 0;

    const auto period = 2 * (length - 1);
    auto i = index % period;
    if (i < 0)
        i += period;
    return i < length ? i : period - i;
}

} // namespace gedit::dsp
