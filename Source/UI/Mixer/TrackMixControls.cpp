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

#include "TrackMixControls.h"

#include "Engine/AudioEngine.h"
#include "UI/Stems/ModelText.h"
#include "UI/Theme.h"

namespace gedit::ui
{

TrackMixControls::TrackMixControls(model::Edit& e) : edit(e)
{
    activator.setOnColour(theme::trackOn);
    activator.setTooltip("Track activator: click to mute or unmute the track");
    activator.onClick = [this]
    {
        if (const auto* t = edit.findTrack(trackId))
            edit.setTrackMuted(trackId, !t->mix.muted);
    };

    solo.setOnColour(theme::solo);
    solo.setTooltip("Solo the track (Cmd-click solos only this track)");
    solo.onClick = [this]
    {
        if (const auto* t = edit.findTrack(trackId))
            edit.setTrackSoloed(trackId, !t->mix.soloed, juce::ModifierKeys::currentModifiers.isCommandDown());
    };

    volume.setRange(static_cast<double>(model::TrackMix::minVolumeDb),
                    static_cast<double>(model::TrackMix::maxVolumeDb), 0.1);
    volume.setDefaultValue(0.0);
    volume.setDragSensitivity(0.25);
    volume.setNumDecimalPlaces(1);
    volume.setDoubleClickResets(true);
    volume.formatValue = formatVolume;
    volume.setTooltip("Track volume: drag to change (Shift for fine), double-click for 0 dB");
    volume.onValueChange = [this](double v) { edit.setTrackVolume(trackId, static_cast<float>(v)); };
    volume.onDragStart = [this] { edit.beginGesture("Track Volume"); };
    volume.onDragEnd = [this] { edit.endGesture(); };

    pan.setRange(-1.0, 1.0, 0.01);
    pan.setDefaultValue(0.0);
    pan.setDragSensitivity(0.01);
    pan.setDoubleClickResets(true);
    pan.formatValue = formatPan;
    pan.parseText = parsePan;
    pan.setTooltip("Track pan: drag to change, double-click to centre");
    pan.onValueChange = [this](double v) { edit.setTrackPan(trackId, static_cast<float>(v)); };
    pan.onDragStart = [this] { edit.beginGesture("Track Pan"); };
    pan.onDragEnd = [this] { edit.endGesture(); };

    meter.setTooltip("Track output level");
}

void TrackMixControls::addTo(juce::Component& parent, bool withPanBox, bool withMeter)
{
    for (auto* c : std::initializer_list<juce::Component*>{&activator, &solo, &volume})
        parent.addAndMakeVisible(c);
    if (withPanBox)
        parent.addAndMakeVisible(pan);
    if (withMeter)
        parent.addAndMakeVisible(meter);
}

void TrackMixControls::setTrack(const model::Track& track, int index)
{
    trackId = track.id;
    activator.setButtonText(juce::String(index + 1));
    activator.setToggleState(!track.mix.muted, juce::dontSendNotification);
    solo.setToggleState(track.mix.soloed, juce::dontSendNotification);
    volume.setValue(static_cast<double>(track.mix.volumeDb), juce::dontSendNotification);
    pan.setValue(static_cast<double>(track.mix.pan), juce::dontSendNotification);
}

void TrackMixControls::updateMeter(const engine::AudioEngine& engine)
{
    meter.setLevels(engine.getTrackLevel(trackId, 0), engine.getTrackLevel(trackId, 1));
}

juce::String TrackMixControls::formatVolume(double db)
{
    if (db <= static_cast<double>(model::TrackMix::minVolumeDb) + 0.05)
        return "-inf dB";
    return juce::String(db, 1) + " dB";
}

juce::String TrackMixControls::formatPan(double p)
{
    const auto amount = juce::roundToInt(std::abs(p) * 50.0);
    if (amount == 0)
        return "C";
    return juce::String(amount) + (p < 0.0 ? "L" : "R");
}

double TrackMixControls::parsePan(const juce::String& text)
{
    const auto t = text.trim().toUpperCase();
    if (t.isEmpty() || t == "C")
        return 0.0;
    const auto amount = juce::jlimit(0.0, 50.0, t.getDoubleValue()) / 50.0;
    return t.endsWithChar('L') || t.startsWithChar('-') ? -std::abs(amount) : amount;
}

// =============================================================================================
namespace
{
enum TrackMenuIds
{
    menuRename = 1,
    menuInsertTrack,
    menuDeleteTrack,
    menuStemsFirst = 50,   // to menuStemsFirst + 10 (addStemMenuItems)
    menuRestoreFirst = 70, // to menuRestoreFirst + 2 (addRestoreMenuItems)
    menuColourBase = 100
};

enum StemMenuOffsets
{
    stemsPanelChoice = 0, // the Stems panel's stems and quality
    stemsCancel,
    stemsQualityFirst, // then stemsPerQuality items for each quality, in ai::getStemQualities() order
    stemsLast = stemsQualityFirst + 3 * 3 - 1
};

// Each quality's items, from stemsQualityFirst + 3 * ai::getStemQualityIndex(quality).
enum StemQualityItems
{
    qualityVocalsInstrumental = 0,
    qualityAllStems,
    qualityPanelStems,
    stemsPerQuality
};

/** Every stem `quality` makes, the instrumental aside: Vocals, Drums, Bass, Other (and Guitar, Piano). */
std::vector<ai::Stem> getAllStems(ai::StemQuality quality)
{
    std::vector<ai::Stem> stems;
    for (const auto stem :
         {ai::Stem::vocals, ai::Stem::drums, ai::Stem::bass, ai::Stem::other, ai::Stem::guitar, ai::Stem::piano})
        if (ai::isStemAvailable(quality, stem))
            stems.push_back(stem);
    return stems;
}

juce::String describeStems(const std::vector<ai::Stem>& stems)
{
    juce::StringArray names;
    for (const auto stem : stems)
        names.add(ai::getStemName(stem));
    return names.joinIntoString(", ");
}
} // namespace

void addStemMenuItems(juce::PopupMenu& menu, const StemMenuActions& actions, const model::Track& track, int firstId)
{
    if (!actions.separate)
        return;

    if (track.clips.empty())
    {
        menu.addItem(firstId + stemsPanelChoice, "Separate Stems (the track has no audio)", false);
        return;
    }

    if (const auto reason = actions.getBlockedReason ? actions.getBlockedReason() : juce::String(); reason.isNotEmpty())
    {
        menu.addItem(firstId + stemsPanelChoice, "Separate Stems (" + reason + ")", false);
        if (actions.cancel)
            menu.addItem(firstId + stemsCancel, "Cancel Stem Separation");
        return;
    }

    const auto panelStems = actions.describePanelStems ? actions.describePanelStems() : juce::String();
    const auto quality = actions.describePanelQuality ? actions.describePanelQuality() : juce::String();

    juce::PopupMenu sub;
    // The stems go on new tracks below this one; the first item uses the Stems panel's choice and quality.
    sub.addSectionHeader("New tracks below");
    if (panelStems.isNotEmpty())
        sub.addItem(firstId + stemsPanelChoice, "Stems Panel Choice: " + panelStems +
                                                    (quality.isNotEmpty() ? " (" + quality + ")" : juce::String()));
    else
        sub.addItem(firstId + stemsPanelChoice, "Stems Panel Choice (no stems ticked there)", false);
    sub.addSeparator();

    // Every quality, whatever the panel is set to.
    for (const auto q : ai::getStemQualities())
    {
        const auto base = firstId + stemsQualityFirst + stemsPerQuality * static_cast<int>(ai::getStemQualityIndex(q));
        const auto all = getAllStems(q);
        juce::PopupMenu items;
        items.addSectionHeader(getQualityName(q) + ": " + getQualityDescription(q));
        items.addItem(base + qualityVocalsInstrumental, "Vocals + Instrumental");
        items.addItem(base + qualityAllStems,
                      "All " + juce::String(static_cast<int>(all.size())) + " Stems: " + describeStems(all));
        items.addItem(base + qualityPanelStems, "Stems Panel Choice", panelStems.isNotEmpty());
        sub.addSubMenu(getQualityName(q), items);
    }
    menu.addSubMenu("Separate Stems" + juce::String::fromUTF8("\xe2\x80\xa6"), sub);
}

bool handleStemMenuResult(const StemMenuActions& actions, const juce::Uuid& trackId, int result, int firstId)
{
    if (result < firstId || result > firstId + stemsLast)
        return false;

    const auto offset = result - firstId;
    if (offset >= stemsQualityFirst)
    {
        const auto index = static_cast<size_t>((offset - stemsQualityFirst) / stemsPerQuality);
        const auto quality = ai::getStemQualities()[juce::jmin(index, size_t{2})];
        if (actions.separate)
            switch ((offset - stemsQualityFirst) % stemsPerQuality)
            {
                case qualityVocalsInstrumental:
                    actions.separate(trackId, {ai::Stem::vocals, ai::Stem::instrumental}, quality);
                    break;
                case qualityAllStems: actions.separate(trackId, getAllStems(quality), quality); break;
                default: actions.separate(trackId, {}, quality); break;
            }
        return true;
    }

    switch (offset)
    {
        case stemsPanelChoice:
            if (actions.separate)
                actions.separate(trackId, {}, std::nullopt);
            break;
        case stemsCancel:
            if (actions.cancel)
                actions.cancel();
            break;
        default: break;
    }
    return true;
}

void addRestoreMenuItems(juce::PopupMenu& menu, const StemMenuActions& actions, const model::Track& track, int firstId)
{
    if (!actions.showRestore)
        return;
    menu.addItem(firstId, "Restore" + juce::String::fromUTF8("\xe2\x80\xa6"), !track.clips.empty());
    if (const auto restored = actions.getRestoredState ? actions.getRestoredState(track.id) : std::nullopt;
        restored.has_value() && actions.useRestored)
    {
        if (*restored)
            menu.addItem(firstId + 1, "Use Original");
        else
            menu.addItem(firstId + 2, "Use Restored");
    }
}

bool handleRestoreMenuResult(const StemMenuActions& actions, const juce::Uuid& trackId, int result, int firstId)
{
    if (result < firstId || result > firstId + 2)
        return false;
    if (result == firstId)
    {
        if (actions.showRestore)
            actions.showRestore(trackId);
    }
    else if (actions.useRestored)
    {
        actions.useRestored(trackId, result == firstId + 2);
    }
    return true;
}

bool deleteSelectedTracks(model::Edit& edit, model::EditorState& editorState)
{
    const auto ids = editorState.getSelectedTracks();
    bool any = false;
    edit.beginGesture(ids.size() == 1 ? "Delete Track" : "Delete Tracks");
    for (const auto& id : ids)
    {
        if (edit.findTrack(id) != nullptr)
        {
            edit.removeTrack(id);
            any = true;
        }
    }
    edit.endGesture();
    editorState.clearTrackSelection();
    return any;
}

void showTrackMenu(model::Edit& edit, model::EditorState& editorState, const juce::Uuid& trackId,
                   juce::Component& target, std::function<void()> onRename, const StemMenuActions* stems)
{
    const auto* track = edit.findTrack(trackId);
    if (track == nullptr)
        return;

    if (!editorState.isTrackSelected(trackId))
        editorState.selectTrack(trackId);

    juce::PopupMenu colours;
    for (int i = 0; i < 8; ++i)
    {
        const auto col = model::clipColourForIndex(i);
        colours.addColouredItem(menuColourBase + i, "Colour " + juce::String(i + 1), col, true, col == track->colour);
    }

    const auto numSelected = editorState.getSelectedTracks().size();
    juce::PopupMenu m;
    m.addItem(menuRename, "Rename");
    m.addSubMenu("Colour", colours);
    if (stems != nullptr)
    {
        m.addSeparator();
        addStemMenuItems(m, *stems, *track, menuStemsFirst);
        addRestoreMenuItems(m, *stems, *track, menuRestoreFirst);
    }
    m.addSeparator();
    m.addItem(menuInsertTrack, "Insert Audio Track");
    m.addItem(menuDeleteTrack, numSelected > 1 ? "Delete Tracks" : "Delete Track");

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withMousePosition(),
                    [&edit, &editorState, trackId, rename = std::move(onRename),
                     stemActions = stems != nullptr ? *stems : StemMenuActions{}](int result)
                    {
                        if (result == 0 || edit.findTrack(trackId) == nullptr)
                            return;
                        if (handleStemMenuResult(stemActions, trackId, result, menuStemsFirst) ||
                            handleRestoreMenuResult(stemActions, trackId, result, menuRestoreFirst))
                            return;
                        if (result >= menuColourBase)
                        {
                            edit.setTrackColour(trackId, model::clipColourForIndex(result - menuColourBase));
                            return;
                        }
                        switch (result)
                        {
                            case menuRename:
                                if (rename)
                                    rename();
                                break;
                            case menuInsertTrack:
                            {
                                const auto index = edit.indexOfTrack(trackId).value_or(0) + 1;
                                editorState.selectTrack(edit.addTrack({}, index));
                                break;
                            }
                            case menuDeleteTrack: deleteSelectedTracks(edit, editorState); break;
                            default: break;
                        }
                    });
}

} // namespace gedit::ui
