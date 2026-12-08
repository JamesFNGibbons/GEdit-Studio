/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "Edit.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace gedit::model
{

/** UI-only state shared by the views: grid quantise, clip/time/track selection, insert marker, follow.
    Not part of the undo history. Changes are broadcast asynchronously (ChangeBroadcaster). */
class EditorState : public juce::ChangeBroadcaster
{
public:
    // --- grid & quantise ------------------------------------------------------------------------
    /** Grid step in beats: 4 = 1 bar, 1 = 1/4, 0.25 = 1/16. Drawn in the views; edits snap to it
        while quantise is on. */
    double getGridDivisionBeats() const noexcept { return gridDivisionBeats; }
    void setGridDivisionBeats(double beats) { set(gridDivisionBeats, juce::jmax(0.0, beats)); }

    /** Quantise (on by default): selections, clip moves and trims, the loop brace, the insert
        marker and region handles all snap to the grid. Holding Cmd bypasses it for one gesture. */
    bool isQuantiseEnabled() const noexcept { return quantiseEnabled; }
    void setQuantiseEnabled(bool enabled) { set(quantiseEnabled, enabled); }

    /** The step edits snap to right now: the grid division, or 0 when quantise is off. */
    double getSnapDivisionBeats() const noexcept { return quantiseEnabled ? gridDivisionBeats : 0.0; }

    double snap(double beat) const noexcept
    {
        const auto d = getSnapDivisionBeats();
        return d > 0.0 ? std::round(beat / d) * d : beat;
    }
    double snapDown(double beat) const noexcept
    {
        const auto d = getSnapDivisionBeats();
        return d > 0.0 ? std::floor(beat / d + Edit::epsilon) * d : beat;
    }

    // --- clip drops ----------------------------------------------------------------------------
    /** Crossfade drops (off by default): a clip dragged over the end or start of another crossfades
        into it instead of just overwriting it (PlaceMode::crossfade). */
    bool isCrossfadeDropEnabled() const noexcept { return crossfadeDrop; }
    void setCrossfadeDropEnabled(bool enabled) { set(crossfadeDrop, enabled); }
    /** How moved and copied clips treat what they land on right now. */
    PlaceMode getPlaceMode() const noexcept { return crossfadeDrop ? PlaceMode::crossfade : PlaceMode::overwrite; }

    // --- time selection (Ableton: drag in the clip area) ----------------------------------------
    const std::optional<BeatRange>& getTimeSelection() const noexcept { return timeSelection; }
    void setTimeSelection(std::optional<BeatRange> r)
    {
        if (r && r->isEmpty())
            r.reset();
        if (r != timeSelection)
        {
            timeSelection = r;
            sendChangeMessage();
        }
    }

    // --- clip selection -------------------------------------------------------------------------
    const juce::Array<juce::Uuid>& getSelectedClips() const noexcept { return selectedClips; }
    bool isSelected(const juce::Uuid& id) const { return selectedClips.contains(id); }
    void selectClip(const juce::Uuid& id, bool addToSelection = false)
    {
        if (!addToSelection)
            selectedClips.clearQuick();
        selectedClips.addIfNotAlreadyThere(id);
        sendChangeMessage();
    }
    void deselectClip(const juce::Uuid& id)
    {
        selectedClips.removeFirstMatchingValue(id);
        sendChangeMessage();
    }
    void setSelectedClips(const juce::Array<juce::Uuid>& ids)
    {
        selectedClips = ids;
        sendChangeMessage();
    }
    void clearClipSelection()
    {
        if (!selectedClips.isEmpty())
        {
            selectedClips.clearQuick();
            sendChangeMessage();
        }
    }
    /** The clip shown in the detail view: the most recently selected one. */
    std::optional<juce::Uuid> getFocusedClip() const
    {
        return selectedClips.isEmpty() ? std::nullopt : std::optional<juce::Uuid>(selectedClips.getLast());
    }

    // --- track selection ------------------------------------------------------------------------
    /** Selected tracks, top to bottom as selected: the track whose header was clicked, the track a
        clip or time was clicked on, or every track a time selection was dragged across. Paste goes
        to the first one; Delete Track removes them all. */
    const juce::Array<juce::Uuid>& getSelectedTracks() const noexcept { return selectedTracks; }
    bool isTrackSelected(const juce::Uuid& id) const { return selectedTracks.contains(id); }
    void setSelectedTracks(const juce::Array<juce::Uuid>& ids)
    {
        if (ids != selectedTracks || (masterSelected && !ids.isEmpty()))
        {
            selectedTracks = ids;
            if (!ids.isEmpty())
                masterSelected = false;
            sendChangeMessage();
        }
    }
    void selectTrack(const juce::Uuid& id) { setSelectedTracks({id}); }
    void clearTrackSelection() { setSelectedTracks({}); }
    /** The first selected track, if any. */
    std::optional<juce::Uuid> getSelectedTrack() const
    {
        return selectedTracks.isEmpty() ? std::nullopt : std::optional<juce::Uuid>(selectedTracks.getFirst());
    }

    // --- device view target (Ableton: click a track or the master to show its devices) ----------
    /** True when the master (its mixer strip) was clicked last: the device view shows the master
        chain. Selecting a track clears it. */
    bool isMasterSelected() const noexcept { return masterSelected; }
    void selectMaster()
    {
        if (!masterSelected)
        {
            masterSelected = true;
            sendChangeMessage();
        }
    }
    /** The chain the device view shows: the master if selected, otherwise the selected track's (or
        nullopt when neither is). */
    std::optional<ChainTarget> getDeviceTarget() const
    {
        if (masterSelected)
            return ChainTarget::master();
        if (const auto t = getSelectedTrack())
            return ChainTarget::track(*t);
        return std::nullopt;
    }

    // --- insert marker: where playback starts and where split acts with no selection ------------
    double getInsertMarkerBeats() const noexcept { return insertMarkerBeats; }
    void setInsertMarkerBeats(double beats) { set(insertMarkerBeats, juce::jmax(0.0, beats)); }

    // --- waveform vertical zoom (amplitude), shared by the arrangement and the sample editor ----
    static constexpr float minWaveformZoom = 1.0f, maxWaveformZoom = 16.0f;
    float getWaveformZoom() const noexcept { return waveformZoom; }
    void setWaveformZoom(float z) { set(waveformZoom, juce::jlimit(minWaveformZoom, maxWaveformZoom, z)); }

    // --- follow playhead ------------------------------------------------------------------------
    bool isFollowEnabled() const noexcept { return followPlayhead; }
    void setFollowEnabled(bool b) { set(followPlayhead, b); }

    // --- detected beats per source (issue #34): auto-warp and the sample editor's guides --------
    /** What the analysis found in a source's audio, in source seconds. Not part of the document: it
        is detected again (or read from the analysis cache) when needed. */
    struct SourceBeats
    {
        std::vector<double> beats;      ///< the beats, following any tempo drift (for auto-warp)
        std::vector<double> transients; ///< clear onsets (guides for placing warp markers)
    };

    /** A source's detected beats, or nullptr if they aren't known yet (see requestSourceBeats). */
    const SourceBeats* getSourceBeats(const juce::Uuid& sourceId) const
    {
        const auto it = sourceBeats.find(sourceId);
        return it != sourceBeats.end() ? &it->second : nullptr;
    }

    /** Store a source's detected beats (the app does, when an analysis finishes), run whatever was
        waiting for them, and tell the views. */
    void setSourceBeats(const juce::Uuid& sourceId, SourceBeats beats)
    {
        sourceBeats[sourceId] = std::move(beats);
        auto waiting = std::move(pendingBeats[sourceId]);
        pendingBeats.erase(sourceId);
        for (auto& callback : waiting)
            if (callback)
                callback();
        sendChangeMessage();
    }

    /** The analysis of a source's beats failed: forget what was waiting for them, so a later request
        tries again. */
    void sourceBeatsFailed(const juce::Uuid& sourceId) { pendingBeats.erase(sourceId); }

    /** Ask for a source's beats: `onReady` runs once they are stored, straight away if they already
        are (and never if the analysis fails). The analysis is started at most once at a time per
        source, through onSourceBeatsWanted. */
    void requestSourceBeats(const juce::Uuid& sourceId, std::function<void()> onReady = {})
    {
        if (getSourceBeats(sourceId) != nullptr)
        {
            if (onReady)
                onReady();
            return;
        }
        const bool started = pendingBeats.count(sourceId) > 0;
        pendingBeats[sourceId].push_back(std::move(onReady));
        if (!started && onSourceBeatsWanted)
            onSourceBeatsWanted(sourceId);
    }

    /** Set by the app: start detecting a source's beats, then call setSourceBeats (or
        sourceBeatsFailed). Message thread. */
    std::function<void(const juce::Uuid& sourceId)> onSourceBeatsWanted;

private:
    template <typename T>
    void set(T& member, T value)
    {
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal")
        const bool changed = member != value;
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        if (changed)
        {
            member = value;
            sendChangeMessage();
        }
    }

    double gridDivisionBeats = 1.0;
    bool quantiseEnabled = true;
    bool crossfadeDrop = false;
    std::optional<BeatRange> timeSelection;
    juce::Array<juce::Uuid> selectedClips;
    juce::Array<juce::Uuid> selectedTracks;
    bool masterSelected = false;
    double insertMarkerBeats = 0.0;
    bool followPlayhead = true;
    float waveformZoom = 1.0f;
    std::map<juce::Uuid, SourceBeats> sourceBeats;
    std::map<juce::Uuid, std::vector<std::function<void()>>> pendingBeats;
};

} // namespace gedit::model
