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

#include "ClipDetailView.h"
#include "Engine/AudioEngine.h"
#include "UI/SourceThumbnails.h"
#include "UI/Theme.h"

namespace gedit::ui
{

ClipDetailView::ClipDetailView(model::Edit& e, model::EditorState& s, engine::AudioEngine& en, SourceThumbnails& t)
    : edit(e),
      editorState(s),
      engine(en),
      thumbnails(t),
      clipBox(e),
      sampleBox(e),
      warpBox(e, s),
      sampleEditor(e, s, en, t)
{
    addChildComponent(clipBox);
    addChildComponent(sampleBox);
    addChildComponent(warpBox);
    addChildComponent(sampleEditor);

    edit.addListener(this);
    editorState.addChangeListener(this);
    thumbnails.addChangeListener(this);

    refresh();
}

ClipDetailView::~ClipDetailView()
{
    thumbnails.removeChangeListener(this);
    editorState.removeChangeListener(this);
    edit.removeListener(this);
}

void ClipDetailView::editChanged() { refresh(); }

void ClipDetailView::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &thumbnails)
        sampleEditor.repaint(); // waveform loading progress
    else
    {
        refresh();              // selection changed
        sampleEditor.repaint(); // waveform zoom / grid division
    }
}

void ClipDetailView::updateSourceInfo(const juce::File& file)
{
    if (file == infoFile)
        return;

    infoFile = file;
    sourceInfo = {};

    // Only the header is read here, so this is quick even for long files.
    if (file.existsAsFile())
        if (std::unique_ptr<juce::AudioFormatReader> reader{engine.getAudioFormats().createReaderFor(file)})
        {
            sourceInfo.sampleRate = reader->sampleRate;
            sourceInfo.numChannels = static_cast<int>(reader->numChannels);
        }
}

void ClipDetailView::refresh()
{
    const auto focused = editorState.getFocusedClip();
    const auto* clip = focused ? edit.findClip(*focused) : nullptr;

    const bool nowHasClip = clip != nullptr;
    if (nowHasClip != hasClip)
    {
        hasClip = nowHasClip;
        clipBox.setVisible(hasClip);
        sampleBox.setVisible(hasClip);
        warpBox.setVisible(hasClip);
        sampleEditor.setVisible(hasClip);
        repaint();
    }

    if (clip == nullptr)
    {
        sampleEditor.setClip(std::nullopt);
        return;
    }

    const auto* source = edit.findSourceOfClip(*clip);
    updateSourceInfo(source != nullptr ? source->file : juce::File());
    clipBox.update(*clip);
    sampleBox.update(*clip, sourceInfo);
    warpBox.update(*clip);
    sampleEditor.setClip(clip->id);
}

void ClipDetailView::paint(juce::Graphics& g)
{
    g.fillAll(theme::background);

    if (!hasClip)
    {
        g.setColour(theme::panel);
        g.fillRect(getLocalBounds());
        g.setColour(theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawText("Select a clip to view its properties", getLocalBounds(), juce::Justification::centred, true);
    }
}

void ClipDetailView::resized()
{
    auto r = getLocalBounds();
    clipBox.setBounds(r.removeFromLeft(ClipBox::preferredWidth));
    r.removeFromLeft(theme::panelGap);
    sampleBox.setBounds(r.removeFromLeft(SampleBox::preferredWidth));
    r.removeFromLeft(theme::panelGap);
    warpBox.setBounds(r.removeFromLeft(WarpBox::preferredWidth));
    r.removeFromLeft(theme::panelGap);
    sampleEditor.setBounds(r);
}

} // namespace gedit::ui
