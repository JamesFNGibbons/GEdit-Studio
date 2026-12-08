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

#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace gedit::ui
{

/** The problem regions the restoration analysis found in each audio file, for the markers drawn on
    clip waveforms (ClipLane, SampleEditor). Keyed by file, so a clip playing the restored version
    (another file) shows none: the markers are what is still to fix.

    Owned by the app; the views keep a pointer and are repainted when it changes. Message thread. */
class RestoreRegions
{
public:
    /** Seconds into the file: [start, end). */
    using Region = std::pair<float, float>;
    using Regions = std::vector<Region>;

    void set(const juce::File& file, Regions regions) { byFile[key(file)] = std::move(regions); }
    void clear(const juce::File& file) { byFile.erase(key(file)); }

    /** `file`'s regions, or nullptr if it hasn't been analysed (or had none). */
    const Regions* find(const juce::File& file) const
    {
        const auto it = byFile.find(key(file));
        return it != byFile.end() && !it->second.empty() ? &it->second : nullptr;
    }

    /** The region of `file` at `seconds`, `toleranceSeconds` either side counting (so a narrow one
        can still be clicked), or nullopt. */
    std::optional<Region> regionAt(const juce::File& file, double seconds, double toleranceSeconds) const
    {
        if (const auto* regions = find(file))
            for (const auto& r : *regions)
                if (seconds >= static_cast<double>(r.first) - toleranceSeconds &&
                    seconds < static_cast<double>(r.second) + toleranceSeconds)
                    return r;
        return std::nullopt;
    }

private:
    static juce::String key(const juce::File& file) { return file.getFullPathName(); }

    std::map<juce::String, Regions> byFile;
};

} // namespace gedit::ui
