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

#include "AI/Stems.h"
#include "UI/Stems/StemPreviewList.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::ui
{

/** What the Stems panel asks to separate. Mirrors engine::StemSeparationRequest (the same fields) until
    the separation engine lands; then this becomes an alias of it. */
struct StemSeparationRequest
{
    juce::File audioFile;
    ai::StemQuality quality = ai::StemQuality::ultra;
    std::vector<ai::Stem> stems;
};

/** The Stems section: shows the track to separate (the selected track, or the first), lets the user pick
    the quality and the stems, and has a Separate button, a progress bar with Cancel and a status line.

    It doesn't run anything itself: onSeparate asks the app to start a separation, and the app reports
    back with setBusy(), setProgress() and setStatus(). With no track it shows an empty state.
    Message thread only. */
class StemsPanel : public juce::Component
{
public:
    /** The track the panel would separate. */
    struct TrackInfo
    {
        juce::Uuid id;
        juce::String name;
        juce::File file; ///< the audio file the track's clips play
        juce::Colour colour;
    };

    StemsPanel();

    /** Show `track` (or the empty state for nullopt). */
    void setTrack(std::optional<TrackInfo> track);
    const std::optional<TrackInfo>& getTrack() const noexcept { return track; }

    /** While busy, the Separate button gives way to a progress bar and Cancel, and the options are locked. */
    void setBusy(bool busy);
    bool isBusy() const noexcept { return busy; }
    /** 0..1, or below 0 for "working, no estimate". */
    void setProgress(float progress);
    /** A line under the button: what happened, or what went wrong (`isError` shows it in red). */
    void setStatus(const juce::String& status, bool isError = false);

    /** Picks `quality` in the quality switch (e.g. the one just installed by the setup wizard). */
    void setQuality(ai::StemQuality quality);

    /** The quality picked in the quality switch. */
    ai::StemQuality getQuality() const;

    /** True if `stem` is ticked, whether or not the quality can make it (getRequest() leaves out the ones
        it can't). */
    bool isStemTicked(ai::Stem stem) const;

    /** Shows `overlay` (the stems setup wizard) over the whole panel in place of its controls, or the
        controls again for nullptr. The overlay isn't owned and must outlive its use here. */
    void setOverlay(juce::Component* overlay);
    juce::Component* getOverlay() const noexcept { return overlay; }

    /** The request the controls describe now (for the shown track). */
    StemSeparationRequest getRequest() const;

    /** Live previews of a separation's stems under the progress bar, one row each (null: none).
        They stay after the separation ends, until replaced or cleared. */
    void setStemPreview(std::shared_ptr<const engine::StemPreview> preview);
    /** The preview rows, for wiring their audition callbacks and notes. */
    StemPreviewList& getStemPreviewList() noexcept { return previewList; }

    /** Separate was clicked. */
    std::function<void(const StemSeparationRequest&)> onSeparate;
    /** Cancel was clicked while busy. */
    std::function<void()> onCancel;
    /** The user picked another quality in the switch (not called by setQuality()). */
    std::function<void(ai::StemQuality)> onQualityChanged;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void updateControls();

    std::optional<TrackInfo> track;
    juce::Component* overlay = nullptr;
    bool busy = false;
    double progress = -1.0; // read by progressBar
    juce::String status;
    bool statusIsError = false;

    juce::Rectangle<int> titleArea, subtitleArea, sourceCard, qualityLabel, qualityHint, stemsLabel, statusArea,
        emptyArea;

    juce::TextButton ultraButton{"Ultra"}, balancedButton{"Balanced"}, fastButton{"Fast"};
    juce::OwnedArray<juce::ToggleButton> stemToggles; // one per entry of selectableStems, in order
    static const std::vector<ai::Stem> selectableStems;
    juce::TextButton separateButton{"Separate"};
    juce::ProgressBar progressBar{progress};
    juce::TextButton cancelButton{"Cancel"};
    StemPreviewList previewList;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemsPanel)
};

} // namespace gedit::ui
