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

#include "MixerView.h"

#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr int titleHeight = theme::clipTitleHeight + 3;
constexpr int masterGap = 6;
} // namespace

// =============================================================================================
class MixerView::MasterStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    MasterStrip(model::Edit& e, model::EditorState& s) : edit(e), editorState(s)
    {
        setTooltip("Master. Click to show its devices (EQ, compressor, limiter...) in the device view.");
        setOpaque(true);
        ChannelStrip::styleFader(fader);
        fader.setTooltip("Master volume: drag to change, double-click for 0 dB");
        fader.onValueChange = [this] { edit.setMasterVolume(static_cast<float>(fader.getValue())); };
        fader.onDragStart = [this] { edit.beginGesture("Master Volume"); };
        fader.onDragEnd = [this] { edit.endGesture(); };
        addAndMakeVisible(fader);

        volume.setRange(static_cast<double>(model::TrackMix::minVolumeDb),
                        static_cast<double>(model::TrackMix::maxVolumeDb), 0.1);
        volume.setDefaultValue(0.0);
        volume.setDragSensitivity(0.25);
        volume.setNumDecimalPlaces(1);
        volume.setDoubleClickResets(true);
        volume.formatValue = TrackMixControls::formatVolume;
        volume.setTooltip("Master volume: drag to change (Shift for fine), double-click for 0 dB");
        volume.onValueChange = [this](double v) { edit.setMasterVolume(static_cast<float>(v)); };
        volume.onDragStart = [this] { edit.beginGesture("Master Volume"); };
        volume.onDragEnd = [this] { edit.endGesture(); };
        addAndMakeVisible(volume);

        addAndMakeVisible(meter);

        update();
    }

    /** Show the edit's master volume. Call on every edit change. */
    void update()
    {
        const auto db = static_cast<double>(edit.getMaster().volumeDb);
        fader.setValue(db, juce::dontSendNotification);
        volume.setValue(db, juce::dontSendNotification);
        repaint(); // the devices badge and the selection mark
    }

    /** Clicked (not dragged): show the master's devices. */
    std::function<void()> onClicked;

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClicked)
            onClicked();
    }

    /** Linear sample peaks of what goes to the audio device: the arrangement after the master
        volume, plus the metronome and browser preview. */
    void updateMeter(const engine::AudioEngine& eng) { meter.setLevels(eng.getOutputLevel(0), eng.getOutputLevel(1)); }

    void paint(juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        g.fillAll(theme::panelRaised);
        g.setColour(theme::outline);
        g.fillRect(r.removeFromLeft(1));

        auto title = r.removeFromTop(titleHeight);
        g.setColour(theme::control);
        g.fillRect(title);
        g.setColour(theme::text);
        g.setFont(theme::font(12.0f, true));
        g.drawText("Master", title, juce::Justification::centred, false);

        if (!edit.getMaster().devices.isEmpty())
        {
            // The master has devices (shown in the device view); dimmed while A/B plays the original.
            g.setColour(edit.getMaster().chainBypassed ? theme::abOriginal : theme::trackDevicesBadge);
            g.setFont(theme::font(theme::deviceLabelFontHeight, true));
            g.drawText("FX", title.withTrimmedRight(4).removeFromRight(20), juce::Justification::centred, false);
        }
        if (editorState.isMasterSelected())
        {
            g.setColour(theme::deviceCardSelected);
            g.fillRect(title.removeFromBottom(2));
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedLeft(1).withTrimmedTop(titleHeight).reduced(5, 4);
        volume.setBounds(r.removeFromBottom(18));
        r.removeFromBottom(4);
        r.removeFromTop(34 + 10 + 18 + 6); // level with the track strips' faders
        ChannelMeter::layoutBesideFader(r, fader, meter);
    }

private:
    model::Edit& edit;
    model::EditorState& editorState;
    juce::Slider fader{juce::Slider::LinearVertical, juce::Slider::NoTextBox};
    NumberBox volume;
    ChannelMeter meter{"Master output (post-fader)"};
};

// =============================================================================================
MixerView::MixerView(model::Edit& e, model::EditorState& s, engine::AudioEngine& eng)
    : edit(e),
      editorState(s),
      engine(eng)
{
    setOpaque(true);
    master = std::make_unique<MasterStrip>(edit, editorState);
    master->onClicked = [this]
    {
        editorState.selectMaster();
        if (onMasterClicked)
            onMasterClicked();
    };
    addAndMakeVisible(*master);

    viewport.setViewedComponent(&stripHolder, false);
    viewport.setScrollBarsShown(false, true);
    viewport.setScrollBarThickness(8);
    addAndMakeVisible(viewport);

    edit.addListener(this);
    editorState.addChangeListener(this);
    updateStrips();
}

MixerView::~MixerView()
{
    stopTimer();
    editorState.removeChangeListener(this);
    edit.removeListener(this);
}

void MixerView::paint(juce::Graphics& g)
{
    g.fillAll(theme::panel);
    if (strips.empty())
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawText("No tracks yet: drop audio files into the arrangement", viewport.getBounds(),
                   juce::Justification::centred, true);
    }
}

void MixerView::resized()
{
    auto r = getLocalBounds();
    master->setBounds(r.removeFromRight(theme::mixerStripWidth));
    r.removeFromRight(masterGap);
    viewport.setBounds(r);

    const auto stripHeight =
        r.getHeight() - (static_cast<int>(strips.size()) * theme::mixerStripWidth > r.getWidth() ? 8 : 0);
    stripHolder.setSize(static_cast<int>(strips.size()) * theme::mixerStripWidth, juce::jmax(0, stripHeight));
    for (size_t i = 0; i < strips.size(); ++i)
        strips[i]->setBounds(static_cast<int>(i) * theme::mixerStripWidth, 0, theme::mixerStripWidth,
                             stripHolder.getHeight());
}

void MixerView::updateStrips()
{
    const auto& tracks = edit.getTracks();

    bool same = strips.size() == tracks.size();
    for (size_t i = 0; same && i < tracks.size(); ++i)
        same = strips[i]->getTrackId() == tracks[i].id;

    if (!same)
    {
        std::vector<std::unique_ptr<ChannelStrip>> old;
        std::swap(old, strips);
        for (const auto& t : tracks)
        {
            auto it = std::find_if(old.begin(), old.end(),
                                   [&](const auto& s) { return s != nullptr && s->getTrackId() == t.id; });
            if (it != old.end())
            {
                strips.push_back(std::move(*it));
                continue;
            }
            strips.push_back(std::make_unique<ChannelStrip>(edit, editorState));
            stripHolder.addAndMakeVisible(*strips.back());
        }
        resized();
        repaint();
    }

    for (size_t i = 0; i < tracks.size(); ++i)
        strips[i]->setTrack(tracks[i], static_cast<int>(i));
}

void MixerView::editChanged()
{
    updateStrips();
    master->update();
}
void MixerView::changeListenerCallback(juce::ChangeBroadcaster*) { updateStrips(); }

void MixerView::visibilityChanged() { updateTimer(); }
void MixerView::parentHierarchyChanged() { updateTimer(); }

void MixerView::updateTimer()
{
    // 60 Hz: the engine's meter levels fall back between reads (0.3 s time constant), so the
    // faster we read, the closer a short peak reads to its true value (within 0.5 dB at 60 Hz).
    if (isShowing())
        startTimerHz(60);
    else
        stopTimer();
}

void MixerView::timerCallback()
{
    if (!isShowing())
    {
        stopTimer();
        return;
    }
    for (auto& s : strips)
        s->updateMeter(engine);
    master->updateMeter(engine);
}

} // namespace gedit::ui
