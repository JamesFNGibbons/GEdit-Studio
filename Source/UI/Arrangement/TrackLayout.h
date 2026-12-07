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

#include <optional>
#include <vector>

namespace gedit::ui
{

/** Vertical layout of the arrangement's stacked track lanes: where each track sits, the empty drop
    area below the last one, and the hit-testing the lanes, headers and file drops need.

    Pure maths in content coordinates (y = 0 at the top of the first track, before vertical
    scrolling), so it can be unit tested without a window. A value type; any thread. */
struct TrackLayout
{
    struct Params
    {
        int availableHeight = 0;  ///< height of the visible track area
        int defaultHeight = 96;   ///< height of a track the user hasn't sized
        int minHeight = 40;       ///< smallest track
        int minDropArea = 40;     ///< empty space always left below several tracks (to drop files)
        int maxFillDropArea = 48; ///< a single track filling the view leaves at most this below it
        int minFillHeight = 120;  ///< ...but gives up that space to stay at least this tall
    };

    std::vector<int> tops, heights;
    int tracksHeight = 0;  ///< bottom of the last track
    int contentHeight = 0; ///< tracks plus the drop area; at least the available height

    /** Lay out tracks top to bottom. `userHeights[i]` is the height the user gave track i, or 0 for
        the default. A single track the user hasn't sized fills the view, less a small drop area. */
    static TrackLayout compute(const std::vector<int>& userHeights, const Params& p)
    {
        TrackLayout l;
        const auto n = userHeights.size();
        const auto avail = juce::jmax(0, p.availableHeight);

        for (size_t i = 0; i < n; ++i)
        {
            int h = 0;
            if (n == 1)
            {
                const auto dropArea = juce::jlimit(0, p.maxFillDropArea, avail - p.minFillHeight);
                const auto fill = juce::jmax(0, avail - dropArea);
                h = userHeights[i] > 0
                        ? juce::jlimit(juce::jmin(p.minHeight, avail), juce::jmax(1, avail), userHeights[i])
                        : fill;
            }
            else
            {
                h = juce::jmax(p.minHeight, userHeights[i] > 0 ? userHeights[i] : p.defaultHeight);
            }
            l.tops.push_back(l.tracksHeight);
            l.heights.push_back(h);
            l.tracksHeight += h;
        }

        const auto dropArea = n == 1 ? 0 : p.minDropArea;
        l.contentHeight = juce::jmax(avail, l.tracksHeight + dropArea);
        return l;
    }

    int size() const noexcept { return static_cast<int>(heights.size()); }
    int getTop(int i) const { return tops[static_cast<size_t>(i)]; }
    int getHeight(int i) const { return heights[static_cast<size_t>(i)]; }
    int getBottom(int i) const { return getTop(i) + getHeight(i); }

    /** The track at content y, or nullopt above the first one or in the drop area. */
    std::optional<int> trackAt(int y) const
    {
        for (int i = 0; i < size(); ++i)
            if (y >= getTop(i) && y < getBottom(i))
                return i;
        return std::nullopt;
    }

    /** The track at y, clamped to the first/last track (for dragging clips between tracks).
        -1 if there are no tracks. */
    int nearestTrack(int y) const
    {
        if (size() == 0)
            return -1;
        if (y < 0)
            return 0;
        return trackAt(y).value_or(size() - 1);
    }

    /** Where a file dropped at y becomes a new track: dropped onto track i it goes below it (i + 1);
        dropped into the area below the last track it goes at the end (size()). */
    int dropInsertIndex(int y) const
    {
        if (y < 0)
            return 0;
        if (const auto t = trackAt(y))
            return *t + 1;
        return size();
    }

    /** y of the indicator line drawn where a track inserted at `index` would go. */
    int insertLineY(int index) const
    {
        if (size() == 0 || index <= 0)
            return 0;
        return index >= size() ? tracksHeight : getTop(index);
    }

    /** The index a dragged track header lands on: how many of the other tracks' midpoints are above
        y. `from` is the dragged track's current index. */
    int reorderIndex(int from, int y) const
    {
        int index = 0;
        for (int i = 0; i < size(); ++i)
            if (i != from && y > getTop(i) + getHeight(i) / 2)
                ++index;
        return index;
    }

    /** Largest vertical scroll offset for a view this tall. */
    int maxScroll(int viewHeight) const { return juce::jmax(0, contentHeight - viewHeight); }
};

} // namespace gedit::ui
