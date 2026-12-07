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

#include "UI/Settings/GeneralSettingsPage.h"

#include "IO/AppSettings.h"
#include "UI/Theme.h"

#include <array>

namespace gedit::ui
{

namespace
{
struct AutosaveChoice
{
    int seconds;
    const char* name;
};

constexpr std::array<AutosaveChoice, 5> autosaveChoices{
    {{0, "Off"}, {30, "Every 30 seconds"}, {60, "Every minute"}, {120, "Every 2 minutes"}, {300, "Every 5 minutes"}}};

const char* const detectHint = "Sets the BPM, bar 1 and key for you. Edit > Detect Tempo and Key runs it at any time.";
const char* const autosaveHint = "Keeps a recovery copy of unsaved work in case the app quits unexpectedly. Your "
                                 "project file is only written when you save.";

constexpr int hintHeight = 2 * static_cast<int>(theme::settingsHintHeight * 1.4f);
} // namespace

GeneralSettingsPage::GeneralSettingsPage(io::AppSettings& appSettings)
    : SettingsPage({pageId, "General", "sliders"}),
      settings(appSettings)
{
    detectTempo.setTooltip("Analyse each file you load for its tempo, first downbeat and key");
    detectTempo.onClick = [this] { settings.setBool(keyDetectTempoOnLoad, detectTempo.getToggleState()); };
    addAndMakeVisible(detectTempo);

    autosaveLabel.setFont(theme::font(theme::settingsTextHeight));
    autosaveLabel.setColour(juce::Label::textColourId, theme::text);
    autosaveLabel.attachToComponent(&autosave, true);
    addAndMakeVisible(autosaveLabel);

    for (size_t i = 0; i < autosaveChoices.size(); ++i)
        autosave.addItem(autosaveChoices[i].name, static_cast<int>(i) + 1);
    autosave.setTooltip("How often a recovery copy of unsaved work is kept");
    autosave.onChange = [this]
    {
        const auto index = autosave.getSelectedItemIndex();
        if (index < 0)
            return;
        const auto seconds = autosaveChoices[static_cast<size_t>(index)].seconds;
        settings.setInt(keyAutosaveSeconds, seconds);
        if (onAutosaveChanged)
            onAutosaveChanged(seconds);
    };
    addAndMakeVisible(autosave);

    load();
}

GeneralSettingsPage::~GeneralSettingsPage() = default;

int GeneralSettingsPage::getAutosaveSeconds(const io::AppSettings& appSettings)
{
    const auto seconds = appSettings.getInt(keyAutosaveSeconds, defaultAutosaveSeconds);
    for (const auto& choice : autosaveChoices)
        if (choice.seconds == seconds)
            return seconds;
    return defaultAutosaveSeconds;
}

bool GeneralSettingsPage::getDetectTempoOnLoad(const io::AppSettings& appSettings)
{
    return appSettings.getBool(keyDetectTempoOnLoad, true);
}

void GeneralSettingsPage::load()
{
    detectTempo.setToggleState(getDetectTempoOnLoad(settings), juce::dontSendNotification);

    const auto seconds = getAutosaveSeconds(settings);
    for (size_t i = 0; i < autosaveChoices.size(); ++i)
        if (autosaveChoices[i].seconds == seconds)
            autosave.setSelectedItemIndex(static_cast<int>(i), juce::dontSendNotification);
}

int GeneralSettingsPage::getContentHeight(int /*width*/) const
{
    return 2 * (theme::settingsRowHeight + hintHeight + theme::settingsPadding);
}

void GeneralSettingsPage::pageShown() { load(); }

void GeneralSettingsPage::paint(juce::Graphics& g)
{
    drawHint(g, detectHint, detectHintArea);
    drawHint(g, autosaveHint, autosaveHintArea);
}

void GeneralSettingsPage::resized()
{
    auto area = getLocalBounds();

    detectTempo.setBounds(area.removeFromTop(theme::settingsRowHeight));
    detectHintArea = area.removeFromTop(hintHeight).withTrimmedLeft(26); // lined up with the toggle's text
    area.removeFromTop(theme::settingsPadding);

    auto row = area.removeFromTop(theme::settingsRowHeight);
    row.removeFromLeft(theme::settingsLabelWidth); // the attached label sits here
    autosave.setBounds(row.removeFromLeft(theme::settingsControlWidth));
    autosaveHintArea = area.removeFromTop(hintHeight);
}

} // namespace gedit::ui
