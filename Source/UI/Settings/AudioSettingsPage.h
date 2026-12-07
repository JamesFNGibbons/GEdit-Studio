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

#include <juce_audio_utils/juce_audio_utils.h>

namespace gedit::ui
{

/** Settings > Audio: where GEdit Studio plays. A summary of the open device (name, sample rate,
    buffer size and latency) above JUCE's device selector: device type, output device and channels,
    sample rate, buffer size and a test tone. Changes apply straight away; AudioDeviceSettings saves them.

    The device manager must outlive the page. Message thread only. */
class AudioSettingsPage : public SettingsPage,
                          private juce::ChangeListener,
                          private juce::ComponentListener,
                          private juce::AsyncUpdater
{
public:
    static constexpr const char* pageId = "audio";

    explicit AudioSettingsPage(juce::AudioDeviceManager& deviceManager);
    ~AudioSettingsPage() override;

    int getContentHeight(int width) const override;
    void pageShown() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** One line describing the open device, e.g. "MacBook Pro Speakers - 48 kHz - 512 samples (10.7 ms)". */
    static juce::String describeDevice(const juce::AudioIODevice* device);

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void componentMovedOrResized(juce::Component&, bool wasMoved, bool wasResized) override;
    void handleAsyncUpdate() override;

    /** JUCE's selector rebuilds its controls when the device changes: give each a tooltip. */
    static void applyTooltips(juce::Component& parent);

    int headerHeight() const;

    juce::AudioDeviceManager& deviceManager;
    juce::AudioDeviceSelectorComponent selector;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioSettingsPage)
};

} // namespace gedit::ui
