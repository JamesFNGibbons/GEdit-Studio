#pragma once

#include "Edit.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <optional>

namespace gedit
{

/** UI-only state shared by the views: grid quantise, selection, insert marker, follow.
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
    std::optional<BeatRange> timeSelection;
    juce::Array<juce::Uuid> selectedClips;
    double insertMarkerBeats = 0.0;
    bool followPlayhead = true;
    float waveformZoom = 1.0f;
};

} // namespace gedit
