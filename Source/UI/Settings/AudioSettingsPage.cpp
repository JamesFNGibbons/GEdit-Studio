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

#include "UI/Settings/AudioSettingsPage.h"

#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
const char* const intro = "Choose the device GEdit Studio plays through. Changes apply straight away and are "
                          "remembered next time.";

/** The text of the label JUCE attaches to a selector control, e.g. "Sample rate:". */
juce::String attachedLabelText(const juce::Component& control)
{
    if (const auto* parent = control.getParentComponent())
        for (const auto* child : parent->getChildren())
            if (const auto* label = dynamic_cast<const juce::Label*>(child))
                if (label->getAttachedComponent() == &control)
                    return label->getText();
    return {};
}

juce::String tooltipForSetting(const juce::String& name)
{
    if (name.containsIgnoreCase("type"))
        return "Which audio system to use (Core Audio on a Mac)";
    if (name.containsIgnoreCase("channels"))
        return "Which of the device's outputs GEdit Studio plays on";
    if (name.containsIgnoreCase("output"))
        return "The device GEdit Studio plays through: speakers, headphones or an audio interface";
    if (name.containsIgnoreCase("sample rate"))
        return "The device's sample rate. Tracks are resampled to it, so any rate works";
    if (name.containsIgnoreCase("buffer"))
        return "Smaller buffers respond faster but use more CPU. Raise it if you hear clicks or dropouts";
    if (name.containsIgnoreCase("test"))
        return "Play a short test tone through the selected output";
    if (name.containsIgnoreCase("control panel"))
        return "Open the device's own control panel";
    if (name.containsIgnoreCase("reset"))
        return "Close and reopen the device";
    return "Audio device setting";
}
} // namespace

AudioSettingsPage::AudioSettingsPage(juce::AudioDeviceManager& manager)
    : SettingsPage({pageId, "Audio", "speaker"}),
      deviceManager(manager),
      selector(manager, 0, 0, 1, 2, false, false, true, false)
{
    selector.setItemHeight(theme::settingsRowHeight);
    selector.addComponentListener(this);
    addAndMakeVisible(selector);
    deviceManager.addChangeListener(this);
    applyTooltips(selector);
}

AudioSettingsPage::~AudioSettingsPage()
{
    cancelPendingUpdate();
    deviceManager.removeChangeListener(this);
    selector.removeComponentListener(this);
}

juce::String AudioSettingsPage::describeDevice(const juce::AudioIODevice* device)
{
    if (device == nullptr)
        return "No output device is open. Choose one below.";

    const auto rate = device->getCurrentSampleRate();
    const auto buffer = device->getCurrentBufferSizeSamples();
    const auto latencySamples = buffer + device->getOutputLatencyInSamples();
    const auto latencyMs = rate > 0.0 ? 1000.0 * latencySamples / rate : 0.0;
    const auto dot = juce::String(" ") + juce::String::fromUTF8("\xc2\xb7") + " ";
    const auto kHz = rate / 1000.0;
    const auto kHzText =
        std::abs(kHz - std::round(kHz)) < 0.01 ? juce::String(juce::roundToInt(kHz)) : juce::String(kHz, 1); // 44.1
    return device->getName() + dot + kHzText + " kHz" + dot + juce::String(buffer) + " samples (" +
           juce::String(latencyMs, 1) + " ms latency)";
}

int AudioSettingsPage::headerHeight() const
{
    // Two lines of intro, a gap, the device summary and a gap before the selector.
    return 2 * static_cast<int>(theme::settingsHintHeight * 1.4f) + theme::settingsRowGap + theme::settingsRowHeight +
           theme::settingsRowGap;
}

int AudioSettingsPage::getContentHeight(int /*width*/) const
{
    return headerHeight() + selector.getHeight() + theme::settingsPadding;
}

void AudioSettingsPage::pageShown()
{
    applyTooltips(selector);
    repaint();
}

void AudioSettingsPage::paint(juce::Graphics& g)
{
    auto area = getLocalBounds();
    drawHint(g, intro, area.removeFromTop(2 * static_cast<int>(theme::settingsHintHeight * 1.4f)));
    area.removeFromTop(theme::settingsRowGap);

    const auto summary = area.removeFromTop(theme::settingsRowHeight);
    g.setColour(theme::panelRaised);
    g.fillRoundedRectangle(summary.toFloat(), theme::cornerRadius);
    auto* device = deviceManager.getCurrentAudioDevice();
    g.setColour(device != nullptr ? theme::text : theme::record);
    g.setFont(theme::font(theme::settingsTextHeight));
    g.drawText(describeDevice(device), summary.reduced(10, 0), juce::Justification::centredLeft, true);
}

void AudioSettingsPage::resized()
{
    // The selector sets its own height to fit its controls.
    selector.setBounds(0, headerHeight(), getWidth(), juce::jmax(selector.getHeight(), theme::settingsRowHeight));
}

void AudioSettingsPage::changeListenerCallback(juce::ChangeBroadcaster*) { triggerAsyncUpdate(); }

void AudioSettingsPage::componentMovedOrResized(juce::Component&, bool /*wasMoved*/, bool wasResized)
{
    if (wasResized)
        triggerAsyncUpdate();
}

void AudioSettingsPage::handleAsyncUpdate()
{
    applyTooltips(selector);
    repaint();
    contentHeightChanged();
}

void AudioSettingsPage::applyTooltips(juce::Component& parent)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* combo = dynamic_cast<juce::ComboBox*>(child))
            combo->setTooltip(tooltipForSetting(attachedLabelText(*combo)));
        else if (auto* button = dynamic_cast<juce::Button*>(child))
            button->setTooltip(tooltipForSetting(button->getButtonText()));
        else if (auto* list = dynamic_cast<juce::ListBox*>(child))
            list->setTooltip(tooltipForSetting("channels"));

        applyTooltips(*child);
    }
}

} // namespace gedit::ui
