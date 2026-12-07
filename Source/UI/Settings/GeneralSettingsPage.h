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

#pragma once

#include "UI/Settings/SettingsPage.h"

#include <functional>

namespace gedit::io
{
class AppSettings;
}

namespace gedit::ui
{

/** Settings > General: how GEdit Studio behaves.
    - Detect tempo and key when a file is loaded ("analysis.detectTempoOnLoad", on by default; read by
      the app each time a file loads).
    - How often unsaved work is autosaved for crash recovery ("general.autosaveSeconds", 0 = off,
      every 30 seconds by default; the app applies it through onAutosaveChanged).

    The settings must outlive the page. Message thread only. */
class GeneralSettingsPage : public SettingsPage
{
public:
    static constexpr const char* pageId = "general";
    static constexpr const char* keyDetectTempoOnLoad = "analysis.detectTempoOnLoad";
    static constexpr const char* keyAutosaveSeconds = "general.autosaveSeconds";
    static constexpr int defaultAutosaveSeconds = 30;

    explicit GeneralSettingsPage(io::AppSettings& settings);
    ~GeneralSettingsPage() override;

    /** The autosave interval in seconds (0 = off), always one of the choices the page offers. */
    static int getAutosaveSeconds(const io::AppSettings& settings);
    /** Whether files are analysed for tempo and key when loaded. */
    static bool getDetectTempoOnLoad(const io::AppSettings& settings);

    /** Called with the new interval in seconds (0 = off) when the user changes it. */
    std::function<void(int seconds)> onAutosaveChanged;

    int getContentHeight(int width) const override;
    void pageShown() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void load();

    io::AppSettings& settings;

    juce::ToggleButton detectTempo{"Detect tempo and key when a file is loaded"};
    juce::Label autosaveLabel{{}, "Autosave for crash recovery"};
    juce::ComboBox autosave;
    juce::Rectangle<int> detectHintArea, autosaveHintArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GeneralSettingsPage)
};

} // namespace gedit::ui
