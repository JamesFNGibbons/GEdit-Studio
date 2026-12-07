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

#include "UI/Settings/AudioDeviceSettings.h"

#include "IO/AppSettings.h"

namespace gedit::ui
{

namespace
{
// The engine plays stereo and records nothing (AudioEngine opens its device the same way).
constexpr int numInputChannels = 0;
constexpr int numOutputChannels = 2;
} // namespace

AudioDeviceSettings::AudioDeviceSettings(juce::AudioDeviceManager& manager, io::AppSettings& appSettings)
    : deviceManager(manager),
      settings(appSettings)
{
    if (const auto saved = juce::parseXML(settings.getString(key)))
        restoreError = deviceManager.initialise(numInputChannels, numOutputChannels, saved.get(), true);

    deviceManager.addChangeListener(this);
}

AudioDeviceSettings::~AudioDeviceSettings() { deviceManager.removeChangeListener(this); }

void AudioDeviceSettings::changeListenerCallback(juce::ChangeBroadcaster*) { save(); }

void AudioDeviceSettings::save()
{
    // Null until something other than the defaults has been chosen.
    if (const auto state = deviceManager.createStateXml())
        settings.setString(key, state->toString(juce::XmlElement::TextFormat().singleLine().withoutHeader()));
}

} // namespace gedit::ui
