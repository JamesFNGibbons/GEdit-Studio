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

#include <juce_audio_devices/juce_audio_devices.h>

namespace gedit::io
{
class AppSettings;
}

namespace gedit::ui
{

/** Remembers the audio device setup (device type, output device, channels, sample rate and buffer
    size) in io::AppSettings under "audio.deviceState", and restores it at launch.

    Construct it once the engine has opened its default device: it reopens the saved setup if there is
    one (falling back to the default device if the saved one is missing, e.g. unplugged), then saves
    every change made in the Audio settings page, or by the system, as it happens.

    Owned by the main component; the device manager and settings must outlive it. Message thread only. */
class AudioDeviceSettings : private juce::ChangeListener
{
public:
    static constexpr const char* key = "audio.deviceState";

    AudioDeviceSettings(juce::AudioDeviceManager& deviceManager, io::AppSettings& settings);
    ~AudioDeviceSettings() override;

    /** The error from reopening the saved setup, if it failed (the default device is used instead). */
    const juce::String& getRestoreError() const noexcept { return restoreError; }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void save();

    juce::AudioDeviceManager& deviceManager;
    io::AppSettings& settings;
    juce::String restoreError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioDeviceSettings)
};

} // namespace gedit::ui
