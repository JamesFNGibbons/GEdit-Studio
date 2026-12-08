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

#include "Model/WarpMarkers.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>

namespace gedit::model
{

namespace
{
/** True if `b` comes after `a` by at least the minimum gaps in both dimensions. */
bool movesOn(const WarpMarker& a, const WarpMarker& b) noexcept
{
    return b.sourceSeconds >= a.sourceSeconds + WarpMarkers::minGapSeconds &&
           b.beat >= a.beat + WarpMarkers::minGapBeats;
}

bool isFinite(const WarpMarker& m) noexcept { return std::isfinite(m.sourceSeconds) && std::isfinite(m.beat); }

bool bySource(const WarpMarker& a, const WarpMarker& b) noexcept { return a.sourceSeconds < b.sourceSeconds; }
} // namespace

bool WarpMarkers::isValid(const std::vector<WarpMarker>& markers) noexcept
{
    for (std::size_t i = 0; i < markers.size(); ++i)
        if (!isFinite(markers[i]) || (i > 0 && !movesOn(markers[i - 1], markers[i])))
            return false;
    return true;
}

std::vector<WarpMarker> WarpMarkers::sanitised(std::vector<WarpMarker> markers)
{
    std::sort(markers.begin(), markers.end(), bySource);
    std::vector<WarpMarker> valid;
    valid.reserve(markers.size());
    for (const auto& m : markers)
        if (isFinite(m) && (valid.empty() || movesOn(valid.back(), m)))
            valid.push_back(m);
    return valid;
}

std::optional<std::size_t> WarpMarkers::insert(std::vector<WarpMarker>& markers, WarpMarker marker)
{
    if (!isFinite(marker))
        return std::nullopt;
    const auto at = std::lower_bound(markers.begin(), markers.end(), marker, bySource);
    if (at != markers.begin() && !movesOn(*(at - 1), marker))
        return std::nullopt;
    if (at != markers.end() && !movesOn(marker, *at))
        return std::nullopt;
    const auto index = static_cast<std::size_t>(std::distance(markers.begin(), at));
    markers.insert(at, marker);
    return index;
}

WarpMarkers::Limits WarpMarkers::sourceLimits(const std::vector<WarpMarker>& markers, std::size_t index) noexcept
{
    constexpr auto far = std::numeric_limits<double>::max();
    Limits limits{0.0, far};
    if (index >= markers.size())
        return limits;
    if (index > 0)
        limits.lowest = juce::jmax(0.0, markers[index - 1].sourceSeconds + minGapSeconds);
    if (index + 1 < markers.size())
        limits.highest = markers[index + 1].sourceSeconds - minGapSeconds;
    limits.highest = juce::jmax(limits.lowest, limits.highest);
    return limits;
}

WarpMarkers::Limits WarpMarkers::beatLimits(const std::vector<WarpMarker>& markers, std::size_t index) noexcept
{
    constexpr auto far = std::numeric_limits<double>::max();
    Limits limits{-far, far};
    if (index >= markers.size())
        return limits;
    if (index > 0)
        limits.lowest = markers[index - 1].beat + minGapBeats;
    if (index + 1 < markers.size())
        limits.highest = markers[index + 1].beat - minGapBeats;
    limits.highest = juce::jmax(limits.lowest, limits.highest);
    return limits;
}

std::optional<double> WarpMarkers::beatForTimelinePosition(const Clip& clip, const ClipTiming& timing,
                                                           std::size_t index, double timelineBeat) noexcept
{
    const auto& m = clip.warpMarkers;
    if (index >= m.size() || !ClipTiming::isWarped(clip))
        return std::nullopt;

    // A timeline beat is timelineStartBeats + w(s) - w(sourceStart), where w is the beat line. Moving
    // one marker's beat changes w only between its neighbours, so where the clip starts decides how.
    const auto start = clip.sourceStartSeconds;
    const auto offset = timelineBeat - clip.timelineStartBeats;
    std::optional<double> beat;

    const bool startBeforePrevious = index > 0 && start <= m[index - 1].sourceSeconds;
    const bool startAfterNext = index + 1 < m.size() && start >= m[index + 1].sourceSeconds;
    if (startBeforePrevious || startAfterNext)
    {
        // w(start) doesn't depend on this marker.
        beat = offset + timing.sourceSecondsToWarpBeat(clip, start);
    }
    else if (index > 0 && start < m[index].sourceSeconds)
    {
        // The clip starts between the previous marker and this one: that stretch stays anchored at the
        // previous marker, and the part of it inside the clip scales with this marker's beat.
        const auto& previous = m[index - 1];
        const auto span = m[index].sourceSeconds - previous.sourceSeconds;
        const auto inside = span > 0.0 ? (m[index].sourceSeconds - start) / span : 0.0;
        if (inside > 0.0)
            beat = previous.beat + offset / inside;
    }

    if (!beat || !std::isfinite(*beat))
        return std::nullopt; // the clip start pins this marker
    return beatLimits(m, index).clamp(*beat);
}

WarpMarker WarpMarkers::markerAt(const Clip& clip, const ClipTiming& timing, double sourceSeconds) noexcept
{
    return {sourceSeconds, timing.sourceSecondsToWarpBeat(clip, sourceSeconds)};
}

int WarpMarkers::addEdgeAnchors(const Clip& clip, const ClipTiming& timing, std::vector<WarpMarker>& markers)
{
    // Measured on the mapping as it is with `markers`.
    auto withMarkers = clip;
    withMarkers.warpMarkers = markers;
    const auto startAnchor = markerAt(withMarkers, timing, clip.sourceStartSeconds);
    const auto endAnchor = markerAt(withMarkers, timing, clip.sourceEndSeconds);

    int added = 0;
    if (markers.empty() || markers.front().sourceSeconds > clip.sourceStartSeconds)
        if (insert(markers, startAnchor))
            ++added;
    if (markers.empty() || markers.back().sourceSeconds < clip.sourceEndSeconds)
        if (insert(markers, endAnchor))
            ++added;
    return added;
}

std::vector<WarpMarker> WarpMarkers::markersFromBeats(const std::vector<double>& beatTimes,
                                                      const AutoWarpOptions& options, double downbeatBeat)
{
    std::vector<double> times;
    times.reserve(beatTimes.size());
    for (const auto t : beatTimes)
        if (std::isfinite(t))
            times.push_back(t);
    std::sort(times.begin(), times.end());
    if (times.size() < 2)
        return {};

    auto period = options.secondsPerBeat;
    if (!(period > 0.0))
    {
        std::vector<double> gaps;
        gaps.reserve(times.size() - 1);
        for (std::size_t i = 1; i < times.size(); ++i)
            if (times[i] > times[i - 1])
                gaps.push_back(times[i] - times[i - 1]);
        if (gaps.empty())
            return {};
        const auto middle = gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2);
        std::nth_element(gaps.begin(), middle, gaps.end());
        period = *middle;
    }
    if (!(period > 0.0))
        return {};

    // Count the beats: each detection is the next beat, or several on if the gap holds more than one
    // (a missed beat). The beat length follows the drift as it goes.
    std::vector<double> kept{times.front()};
    std::vector<long long> counts{0};
    for (std::size_t i = 1; i < times.size(); ++i)
    {
        const auto gap = times[i] - kept.back();
        if (gap < 0.25 * period)
            continue; // a double detection
        const auto steps = juce::jmax(1LL, static_cast<long long>(std::llround(gap / period)));
        kept.push_back(times[i]);
        counts.push_back(counts.back() + steps);
        period = 0.75 * period + 0.25 * gap / static_cast<double>(steps);
    }
    if (kept.size() < 2)
        return {};

    // The beat nearest bar 1 is the reference: markers fall every beatsPerMarker beats from it.
    std::size_t reference = 0;
    for (std::size_t i = 1; i < kept.size(); ++i)
        if (std::abs(kept[i] - options.downbeatSeconds) < std::abs(kept[reference] - options.downbeatSeconds))
            reference = i;

    const auto every = static_cast<long long>(juce::jmax(1, options.beatsPerMarker));
    std::vector<WarpMarker> markers;
    markers.reserve(kept.size() / static_cast<std::size_t>(every) + 2);
    for (std::size_t i = 0; i < kept.size(); ++i)
    {
        const auto fromReference = counts[i] - counts[reference];
        if (((fromReference % every) + every) % every != 0)
            continue;
        markers.push_back({kept[i], downbeatBeat + static_cast<double>(fromReference)});
    }
    return sanitised(std::move(markers));
}

} // namespace gedit::model
