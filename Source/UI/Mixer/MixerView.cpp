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
class MixerView::MasterStrip : public juce::Component
{
public:
    MasterStrip()
    {
        setOpaque(true);
        // TODO(#97): the master volume is display-only until the edit stores a master gain (and the
        // engine applies it); the fader shows unity gain and can't be moved yet.
        ChannelStrip::styleFader(fader);
        fader.setValue(0.0, juce::dontSendNotification);
        fader.setEnabled(false);
        fader.setTooltip("Master volume (not adjustable yet)");
        addAndMakeVisible(fader);

        meter.setVertical(true);
        meter.setTooltip("Master output level");
        addAndMakeVisible(meter);
    }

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

        g.setColour(theme::textDim);
        g.setFont(theme::font(11.0f));
        g.drawText("0.0 dB", valueArea, juce::Justification::centred, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedLeft(1).withTrimmedTop(titleHeight).reduced(5, 4);
        valueArea = r.removeFromBottom(18);
        r.removeFromBottom(4);
        r.removeFromTop(34 + 10 + 18 + 6); // level with the track strips' faders
        meter.setBounds(r.removeFromRight(10));
        r.removeFromRight(4);
        fader.setBounds(r);
    }

private:
    juce::Slider fader{juce::Slider::LinearVertical, juce::Slider::NoTextBox};
    LevelMeter meter;
    juce::Rectangle<int> valueArea;
};

// =============================================================================================
MixerView::MixerView(model::Edit& e, model::EditorState& s, engine::AudioEngine& eng)
    : edit(e),
      editorState(s),
      engine(eng)
{
    setOpaque(true);
    master = std::make_unique<MasterStrip>();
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

void MixerView::editChanged() { updateStrips(); }
void MixerView::changeListenerCallback(juce::ChangeBroadcaster*) { updateStrips(); }

void MixerView::visibilityChanged() { updateTimer(); }
void MixerView::parentHierarchyChanged() { updateTimer(); }

void MixerView::updateTimer()
{
    if (isShowing())
        startTimerHz(30);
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
