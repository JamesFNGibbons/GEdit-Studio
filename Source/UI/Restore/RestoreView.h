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

#include "DSP/Restoration/Restoration.h"
#include "Engine/RestoreAudition.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace gedit::ui
{

/** The Restore view in the Studio's bottom panel: restoration of the selected track's audio, as a
    row of compact cards in the spirit of Ableton's devices (scrolling sideways when the panel is
    narrow):

    - Assessment: a score ring (0-100), the analysis's guess at the source ("Vinyl rip") and its
      findings in plain English with a severity dot each, and Analyse;
    - Mode: Auto / Vinyl / Tape / Old MP3 / CD / Gentle / Custom chips. Auto uses the assessment;
    - one card per module (De-click, De-crackle, De-hiss, De-hum, De-clip): on/off, one strength
      knob, and a badge with what the analysis found ("~40/min", "50 Hz", "0.3% clipped"). Changing
      any of them switches the mode to Custom;
    - A/B preview: Preview renders a short loop, then Original / Restored / Difference audition it,
      level-matched, switching at the same place;
    - Restore Track, with progress and Cancel, then "Using Restored" and a switch back.

    Restoration is offline: nothing here processes audio. It asks the app through the callbacks and
    the app reports back (setAssessment(), setBusy(), setPreview()...). The mode and settings are
    remembered per audio file while the app runs. Message thread only. */
class RestoreView : public juce::Component
{
public:
    /** The track shown, and the audio its clips play. */
    struct TrackInfo
    {
        juce::Uuid trackId;
        juce::String name;
        juce::Colour colour;
        juce::Uuid sourceId;        ///< the original source (model::Edit::findOriginalSource)
        juce::File file;            ///< the original's file: what is analysed and restored
        bool hasRestored = false;   ///< a restored version exists
        bool usingRestored = false; ///< the clips play it

        bool operator==(const TrackInfo&) const = default;
    };

    /** Where the A/B preview is. */
    enum class PreviewState
    {
        none,
        rendering,
        ready
    };

    RestoreView();
    ~RestoreView() override;

    /** Show `track` (or the empty state for nullopt). Its remembered mode and settings come back. */
    void setTrack(std::optional<TrackInfo> track);
    const std::optional<TrackInfo>& getTrack() const noexcept { return track; }

    /** The shown track's assessment (nullopt: not analysed). In Auto mode the settings follow it. */
    void setAssessment(std::optional<dsp::QualityReport> report);
    bool hasAssessment() const noexcept { return report.has_value(); }
    /** While analysing, the assessment card shows progress (0..1, below 0: no estimate). */
    void setAnalysing(bool analysing, float progress = -1.0f);
    bool isAnalysing() const noexcept { return analysing; }

    /** The settings the controls describe now, and their mode. */
    const dsp::RestorationSettings& getSettings() const noexcept { return settings; }
    dsp::RestoreMode getMode() const noexcept { return mode; }
    /** Picks `mode` (Auto takes the assessment into account), as clicking its chip does. */
    void setMode(dsp::RestoreMode mode);

    /** The A/B card: rendering, or ready with the region and the level match applied (dB). */
    void setPreview(PreviewState state, double startSeconds = 0.0, double lengthSeconds = 0.0,
                    float levelMatchDb = 0.0f);
    /** Which version the audition plays (nullopt: stopped); lights its button. */
    void setAuditioning(std::optional<engine::RestoreVersion> version);

    /** While busy restoring, Restore Track gives way to a progress bar and Cancel. */
    void setBusy(bool busy);
    bool isBusy() const noexcept { return busy; }
    /** 0..1, or below 0 for "working, no estimate". */
    void setProgress(float progress);
    /** A line in the apply card: what happened, or what went wrong (`isError` shows it in red). */
    void setStatus(const juce::String& status, bool isError = false);

    /** Analyse was clicked (or the view wants the shown track analysed). */
    std::function<void()> onAnalyse;
    /** Preview was clicked: render an A/B of the current settings. */
    std::function<void()> onPreview;
    /** Audition `version` of the rendered preview (looping). */
    std::function<void(engine::RestoreVersion)> onAudition;
    /** Stop the audition. */
    std::function<void()> onStopAudition;
    /** The settings changed (any control): an existing preview no longer matches them. */
    std::function<void()> onSettingsChanged;
    /** Restore Track was clicked. */
    std::function<void()> onRestore;
    /** Cancel was clicked while busy. */
    std::function<void()> onCancel;
    /** "Switch to Original" (false) or "Use Restored" (true) was clicked. */
    std::function<void(bool restored)> onUseRestored;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Rack;
    struct ModuleControls;

    void paintRack(juce::Graphics&, juce::Rectangle<int> visible) const;
    void layoutRack();
    void updateControls();
    /** Puts the settings into the module controls and lights the mode chip. */
    void showSettings();
    /** A module control changed: read it back, and the mode becomes Custom. */
    void moduleChanged();
    void remember();

    std::optional<TrackInfo> track;
    std::optional<dsp::QualityReport> report;
    bool analysing = false;
    float analyseProgress = -1.0f;
    dsp::RestoreMode mode = dsp::RestoreMode::automatic;
    dsp::RestorationSettings settings;
    /** Each file's mode and settings, while the app runs. */
    std::map<juce::String, std::pair<dsp::RestoreMode, dsp::RestorationSettings>> remembered;

    PreviewState previewState = PreviewState::none;
    double previewStart = 0.0, previewLength = 0.0;
    float levelMatchDb = 0.0f;
    std::optional<engine::RestoreVersion> auditioning;

    bool busy = false;
    double progress = -1.0; // read by progressBar
    juce::String status;
    bool statusIsError = false;

    // Card areas, in rack coordinates (layoutRack()).
    juce::Rectangle<int> assessmentCard, modeCard, previewCard, applyCard;
    std::array<juce::Rectangle<int>, 5> moduleCards{};

    std::unique_ptr<Rack> rack;
    juce::Viewport viewport;

    juce::TextButton analyseButton{"Analyse"};
    juce::OwnedArray<juce::TextButton> modeChips; // one per getRestoreModes()
    juce::OwnedArray<ModuleControls> modules;     // one per getRestoreModules()
    juce::TextButton previewButton{"Preview"};
    juce::TextButton originalButton{"Original"}, restoredButton{"Restored"}, differenceButton{"Difference"};
    juce::TextButton restoreButton{"Restore Track"};
    juce::ProgressBar progressBar{progress};
    juce::TextButton cancelButton{"Cancel"};
    juce::TextButton switchButton{"Switch to Original"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestoreView)
};

} // namespace gedit::ui
