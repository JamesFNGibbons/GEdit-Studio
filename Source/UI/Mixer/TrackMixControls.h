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
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Widgets/LevelMeter.h"
#include "UI/Widgets/NumberBox.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** The per-track mixer controls shared by the arrangement's track headers and the mixer's channel
    strips, so both behave the same: the track activator (Ableton's numbered mute button: lit while
    the track plays), Solo (Cmd-click solos exclusively), volume and pan value boxes (drag, or
    double-click to reset) and a stereo meter.

    Not a component: the owner adds the widgets to itself (addTo) and lays them out. Every change
    goes through model::Edit; a volume or pan drag is one undo step. Message thread. */
class TrackMixControls
{
public:
    explicit TrackMixControls(model::Edit&);

    /** Make the widgets children of `parent` (the meter and pan box only if asked). */
    void addTo(juce::Component& parent, bool withPanBox = true, bool withMeter = true);

    /** Show a track's values. `index` is its position (the activator shows index + 1). */
    void setTrack(const model::Track&, int index);
    const juce::Uuid& getTrackId() const noexcept { return trackId; }

    /** Pull the track's meter level from the engine. Call at the owner's refresh rate (~30 Hz). */
    void updateMeter(const engine::AudioEngine&);

    ToggleTextButton activator{"1", juce::Colours::transparentBlack};
    ToggleTextButton solo{"S", juce::Colours::transparentBlack};
    NumberBox volume, pan;
    LevelMeter meter;

    /** "-inf dB" at the bottom of the range, otherwise e.g. "-3.0 dB". */
    static juce::String formatVolume(double db);
    /** "C" in the centre, otherwise e.g. "25L" / "40R". */
    static juce::String formatPan(double pan);
    static double parsePan(const juce::String& text);

private:
    model::Edit& edit;
    juce::Uuid trackId;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackMixControls)
};

/** Stem separation as offered by the track and clip right-click menus. The app supplies it (it runs the
    same separation as the Stems panel's Separate button); a menu given none leaves the items out.
    Every function is optional. Message thread. */
struct StemMenuActions
{
    /** Why no separation can start now (e.g. one is already running), or empty if one can. */
    std::function<juce::String()> getBlockedReason;
    /** The Stems panel's current choice in words, e.g. "Vocals, Drums, Bass, Other", or empty if no stem is
        ticked there. */
    std::function<juce::String()> describePanelStems;
    /** The Stems panel's current quality in words ("Fast", "Balanced" or "Ultra"). */
    std::function<juce::String()> describePanelQuality;
    /** Separate the track's audio and put the stems below it. Empty `stems`: the stems ticked in the Stems
        panel. No `quality`: the Stems panel's. */
    std::function<void(const juce::Uuid& trackId, std::vector<ai::Stem> stems, std::optional<ai::StemQuality> quality)>
        separate;
    /** Stop the separation that is running. */
    std::function<void()> cancel;

    // Restoration, offered next to it (addRestoreMenuItems). Without showRestore it is left out.
    /** Open the bottom panel's Restore view on the track ("Restore..."). */
    std::function<void(const juce::Uuid& trackId)> showRestore;
    /** Whether the track's audio has a restored version: nullopt if not, else whether its clips play it. */
    std::function<std::optional<bool>(const juce::Uuid& trackId)> getRestoredState;
    /** Play the restored (true) or original (false) version of the track's audio. */
    std::function<void(const juce::Uuid& trackId, bool restored)> useRestored;
};

/** Add "Restore..." and, when the track's audio has a restored version, "Use Original" or "Use
    Restored" to `menu`. Uses the item ids `firstId` to firstId + 2; pass a result to
    handleRestoreMenuResult. Does nothing without `actions.showRestore`. */
void addRestoreMenuItems(juce::PopupMenu& menu, const StemMenuActions& actions, const model::Track& track, int firstId);
/** Act on a menu result if it is one of addRestoreMenuItems' items (returns true then). */
bool handleRestoreMenuResult(const StemMenuActions& actions, const juce::Uuid& trackId, int result, int firstId);

/** Add the "Separate Stems" submenu for `track` to `menu`: the Stems panel's choice, then a submenu per
    quality (Fast, Balanced, Ultra) with Vocals + Instrumental, all its stems and the panel's stems. With a separation running it is a disabled item saying so, plus "Cancel Stem
    Separation"; for a track without clips, a disabled item saying there is nothing to separate. Uses the
    item ids from `firstId` to firstId + 10; pass a result to handleStemMenuResult. Does nothing without
    `actions.separate`. */
void addStemMenuItems(juce::PopupMenu& menu, const StemMenuActions& actions, const model::Track& track, int firstId);
/** Act on a menu result if it is one of addStemMenuItems' items (returns true then). */
bool handleStemMenuResult(const StemMenuActions& actions, const juce::Uuid& trackId, int result, int firstId);

/** The track right-click menu shared by headers and strips: Rename, Colour, Separate Stems (when `stems` is
    given), Insert Audio Track, Delete Track. `onRename` starts renaming in the caller's name field.
    Message thread. */
void showTrackMenu(model::Edit&, model::EditorState&, const juce::Uuid& trackId, juce::Component& target,
                   std::function<void()> onRename, const StemMenuActions* stems = nullptr);

/** Delete the selected tracks (one undo step) and clear the selection. Returns false if none were. */
bool deleteSelectedTracks(model::Edit&, model::EditorState&);

} // namespace gedit::ui
