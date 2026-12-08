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

#include "Model/ClipTiming.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace gedit::ui
{

/** The sample editor's warp-marker maths (issue #34), kept free of components so it can be tested.

    The sample editor draws a warped clip's source through its warp map: its horizontal axis is the
    clip's beat line, in "display seconds" (warp beats times the source's own seconds per beat). So
    stretches between markers visibly stretch and squeeze, and the source's beat grid stays steady.
    For an unwarped clip, or a warped one without markers, display seconds are source seconds. The
    mapping and hit-testing work on any thread without allocating; autoWarp() is message-thread only. */
struct WarpMarkerLayout
{
    /** True if `clip` is drawn through its warp map (it is warped). */
    static bool drawsWarped(const model::Clip* clip) noexcept
    {
        return clip != nullptr && model::ClipTiming::isWarped(*clip);
    }

    /** A position in the clip's source (seconds) on the display axis. */
    static double toDisplay(const model::Clip* clip, const model::ClipTiming& timing, double sourceSeconds) noexcept
    {
        if (!drawsWarped(clip))
            return sourceSeconds;
        return timing.sourceSecondsToWarpBeat(*clip, sourceSeconds) * timing.sourceSecondsPerBeat(*clip);
    }

    /** A position on the display axis as seconds of the clip's source. */
    static double fromDisplay(const model::Clip* clip, const model::ClipTiming& timing, double display) noexcept
    {
        if (!drawsWarped(clip))
            return display;
        return timing.warpBeatToSourceSeconds(*clip, display / timing.sourceSecondsPerBeat(*clip));
    }

    /** The marker whose handle is nearest `x` (pixels), if one is within `tolerance` pixels.
        `toX(sourceSeconds)` gives a source position's x. */
    template <typename ToX>
    static std::optional<std::size_t> markerNear(const std::vector<model::WarpMarker>& markers, ToX&& toX, float x,
                                                 float tolerance)
    {
        std::optional<std::size_t> best;
        auto bestDistance = tolerance;
        for (std::size_t i = 0; i < markers.size(); ++i)
        {
            const auto distance = std::abs(static_cast<float>(toX(markers[i].sourceSeconds)) - x);
            if (distance <= bestDistance)
            {
                best = i;
                bestDistance = distance;
            }
        }
        return best;
    }

    /** `sourceSeconds` moved onto the nearest of `transients` (sorted) if one is within `tolerance`
        seconds; otherwise unchanged. */
    static double snapToTransient(double sourceSeconds, const std::vector<double>& transients,
                                  double tolerance) noexcept
    {
        const auto at = std::lower_bound(transients.begin(), transients.end(), sourceSeconds);
        auto best = sourceSeconds;
        auto bestDistance = tolerance;
        if (at != transients.end() && *at - sourceSeconds <= bestDistance)
        {
            best = *at;
            bestDistance = *at - sourceSeconds;
        }
        if (at != transients.begin() && sourceSeconds - *(at - 1) <= bestDistance)
            best = *(at - 1);
        return best;
    }

    /** The detected beats and transients for a clip's source: its own, or (for a restored version,
        which keeps the original's timing) the original's. nullptr if neither is known yet. */
    static const model::EditorState::SourceBeats* beatsFor(const model::Edit& edit, const model::EditorState& state,
                                                           const juce::Uuid& sourceId)
    {
        if (const auto* own = state.getSourceBeats(sourceId))
            return own;
        if (const auto* original = edit.findOriginalSource(sourceId); original != nullptr && original->id != sourceId)
            return state.getSourceBeats(original->id);
        return nullptr;
    }

    /** "Auto-Warp from Beats" on a clip: detects its source's beats first if they aren't known yet,
        then lets Edit::autoWarpClip place a marker every `beatsPerMarker` beats. `edit` and `state`
        must outlive the analysis (they belong to the app). Message thread. */
    static void autoWarp(model::Edit& edit, model::EditorState& state, const juce::Uuid& clipId, int beatsPerMarker)
    {
        const auto* clip = edit.findClip(clipId);
        if (clip == nullptr)
            return;
        auto sourceId = clip->sourceId;
        if (state.getSourceBeats(sourceId) == nullptr)
            if (const auto* original = edit.findOriginalSource(sourceId);
                original != nullptr && state.getSourceBeats(original->id) != nullptr)
                sourceId = original->id;

        auto* editPtr = &edit;
        auto* statePtr = &state;
        state.requestSourceBeats(sourceId,
                                 [editPtr, statePtr, clipId, sourceId, beatsPerMarker]
                                 {
                                     if (const auto* beats = statePtr->getSourceBeats(sourceId))
                                         editPtr->autoWarpClip(clipId, beats->beats, beatsPerMarker);
                                 });
    }
};

} // namespace gedit::ui
