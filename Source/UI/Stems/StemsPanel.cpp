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

#include "UI/Stems/StemsPanel.h"

#include "UI/Theme.h"

#include <initializer_list>

namespace gedit::ui
{

namespace
{
constexpr int qualityRadioGroup = 4201;
constexpr int labelGap = 6, groupGap = 18;
constexpr int titleHeight = 34, subtitleHeight = 20;
constexpr int labelHeight = 14, hintHeight = 18, statusHeight = 18;
constexpr int segmentWidth = 110, stemToggleWidth = 140, stemTogglesPerRow = 4;

juce::String getStemTooltip(ai::Stem stem)
{
    switch (stem)
    {
        case ai::Stem::vocals: return "Vocals: the singing and spoken parts, on a track of their own.";
        case ai::Stem::drums: return "Drums: kick, snare, hats and percussion, on a track of their own.";
        case ai::Stem::bass: return "Bass: the bass line, on a track of its own.";
        case ai::Stem::guitar: return "Guitar: guitars, on a track of their own.";
        case ai::Stem::piano: return "Piano: piano and keys, on a track of their own.";
        case ai::Stem::other: return "Other: everything the other stems don't cover (synths, pads, effects).";
        case ai::Stem::instrumental: return "Instrumental: everything but the vocals, on one track.";
    }
    return {};
}

juce::String qualityHintFor(ai::StemQuality quality)
{
    return quality == ai::StemQuality::ultra ? "Cleanest separation: several models combined. Takes longer."
                                             : "One model, one pass. Quicker, a little less clean.";
}

void styleSegment(juce::TextButton& b)
{
    b.setClickingTogglesState(true);
    b.setRadioGroupId(qualityRadioGroup, juce::dontSendNotification);
    b.setWantsKeyboardFocus(false);
}
} // namespace

const std::vector<ai::Stem> StemsPanel::selectableStems{ai::Stem::vocals,      ai::Stem::drums,  ai::Stem::bass,
                                                        ai::Stem::other,       ai::Stem::guitar, ai::Stem::piano,
                                                        ai::Stem::instrumental};

StemsPanel::StemsPanel()
{
    styleSegment(ultraButton);
    styleSegment(fastButton);
    ultraButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    fastButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    ultraButton.setToggleState(true, juce::dontSendNotification);
    ultraButton.setTooltip("Ultra: the best separation, combining several models. Slower.");
    fastButton.setTooltip("Fast: one model, one pass. Quicker, with a little more bleed between stems.");
    ultraButton.onClick = [this] { repaint(); };
    fastButton.onClick = [this] { repaint(); };

    for (const auto stem : selectableStems)
    {
        auto* t = stemToggles.add(new juce::ToggleButton(ai::getStemName(stem)));
        // The four core stems are ticked by default; guitar, piano and the instrumental are extras.
        t->setToggleState(stem == ai::Stem::vocals || stem == ai::Stem::drums || stem == ai::Stem::bass ||
                              stem == ai::Stem::other,
                          juce::dontSendNotification);
        t->setWantsKeyboardFocus(false);
        t->onClick = [this] { updateControls(); };
        t->setTooltip(getStemTooltip(stem));
        addChildComponent(t);
    }

    separateButton.setColour(juce::TextButton::buttonColourId, theme::accent);
    separateButton.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);
    separateButton.setWantsKeyboardFocus(false);
    separateButton.setTooltip("Separate the track into the ticked stems. Each stem lands on a new track below "
                              "it, lined up with every clip.");
    separateButton.onClick = [this]
    {
        if (onSeparate && track && !busy)
            onSeparate(getRequest());
    };

    progressBar.setColour(juce::ProgressBar::foregroundColourId, theme::accent);
    progressBar.setColour(juce::ProgressBar::backgroundColourId, theme::control);
    progressBar.setTooltip("How far the separation has got.");

    cancelButton.setWantsKeyboardFocus(false);
    cancelButton.setTooltip("Stop separating. Nothing is added to the arrangement.");
    cancelButton.onClick = [this]
    {
        if (onCancel)
            onCancel();
    };

    for (auto* c : std::initializer_list<juce::Component*>{&ultraButton, &fastButton, &separateButton, &progressBar,
                                                           &cancelButton})
        addChildComponent(c);
    addChildComponent(previewList);
    updateControls();
}

void StemsPanel::setStemPreview(std::shared_ptr<const engine::StemPreview> preview)
{
    previewList.setPreview(std::move(preview));
    previewList.setRunning(busy);
    updateControls();
    resized();
    repaint();
}

void StemsPanel::setTrack(std::optional<TrackInfo> t)
{
    const auto same =
        t.has_value() == track.has_value() &&
        (!t || (t->id == track->id && t->name == track->name && t->file == track->file && t->colour == track->colour));
    if (same)
        return;
    track = std::move(t);
    updateControls();
    repaint();
}

void StemsPanel::setBusy(bool b)
{
    if (busy == b)
        return;
    busy = b;
    if (busy)
        progress = -1.0;
    previewList.setRunning(busy);
    updateControls();
    repaint();
}

void StemsPanel::setProgress(float p) { progress = p < 0.0f ? -1.0 : juce::jlimit(0.0, 1.0, static_cast<double>(p)); }

void StemsPanel::setStatus(const juce::String& s, bool isError)
{
    status = s;
    statusIsError = isError;
    repaint(statusArea);
}

StemSeparationRequest StemsPanel::getRequest() const
{
    StemSeparationRequest request;
    if (track)
        request.audioFile = track->file;
    request.quality = fastButton.getToggleState() ? ai::StemQuality::fast : ai::StemQuality::ultra;
    for (size_t i = 0; i < selectableStems.size(); ++i)
        if (stemToggles[static_cast<int>(i)]->getToggleState())
            request.stems.push_back(selectableStems[i]);
    return request;
}

void StemsPanel::updateControls()
{
    const bool hasTrack = track.has_value();
    bool anyStem = false;
    for (auto* c : std::initializer_list<juce::Component*>{&ultraButton, &fastButton})
    {
        c->setVisible(hasTrack);
        c->setEnabled(!busy);
    }
    for (auto* t : stemToggles)
    {
        t->setVisible(hasTrack);
        t->setEnabled(!busy);
        anyStem = anyStem || t->getToggleState();
    }
    separateButton.setVisible(hasTrack && !busy);
    separateButton.setEnabled(anyStem);
    progressBar.setVisible(hasTrack && busy);
    cancelButton.setVisible(hasTrack && busy);
    previewList.setVisible(hasTrack && previewList.getPreview() != nullptr);
}

void StemsPanel::setQuality(ai::StemQuality quality)
{
    (quality == ai::StemQuality::fast ? fastButton : ultraButton).setToggleState(true, juce::dontSendNotification);
    repaint();
}

void StemsPanel::setOverlay(juce::Component* newOverlay)
{
    if (overlay == newOverlay)
        return;
    if (overlay != nullptr)
        removeChildComponent(overlay);
    overlay = newOverlay;
    if (overlay != nullptr)
    {
        addAndMakeVisible(*overlay);
        overlay->setBounds(getLocalBounds());
    }
    repaint();
}

void StemsPanel::resized()
{
    if (overlay != nullptr)
        overlay->setBounds(getLocalBounds());

    const auto bounds = getLocalBounds();
    emptyArea = bounds.withSizeKeepingCentre(juce::jmin(theme::stemsPanelWidth, bounds.getWidth() - 40), 80);

    const auto width = juce::jmin(theme::stemsPanelWidth, bounds.getWidth() - 2 * theme::stemsPadding);
    constexpr int controlsHeight = titleHeight + subtitleHeight + groupGap + theme::stemsSourceCardHeight + groupGap +
                                   labelHeight + labelGap + theme::stemsRowHeight + hintHeight + groupGap +
                                   labelHeight + labelGap + 2 * theme::stemsRowHeight + groupGap +
                                   theme::stemsSeparateHeight + 10 + statusHeight;
    const auto previewHeight =
        previewList.getPreview() != nullptr ? StemPreviewList::getHeightFor(previewList.getNumStems()) : 0;
    const auto height = controlsHeight + (previewHeight > 0 ? theme::stemsPreviewTopGap + previewHeight : 0);
    auto column = bounds.withSizeKeepingCentre(width, juce::jmin(height, bounds.getHeight()));

    titleArea = column.removeFromTop(titleHeight);
    subtitleArea = column.removeFromTop(subtitleHeight);
    column.removeFromTop(groupGap);
    sourceCard = column.removeFromTop(theme::stemsSourceCardHeight);
    column.removeFromTop(groupGap);

    qualityLabel = column.removeFromTop(labelHeight);
    column.removeFromTop(labelGap);
    auto qualityRow = column.removeFromTop(theme::stemsRowHeight);
    ultraButton.setBounds(qualityRow.removeFromLeft(segmentWidth));
    fastButton.setBounds(qualityRow.removeFromLeft(segmentWidth));
    qualityHint = column.removeFromTop(hintHeight).withTrimmedTop(4);
    column.removeFromTop(groupGap);

    stemsLabel = column.removeFromTop(labelHeight);
    column.removeFromTop(labelGap);
    for (int i = 0; i < stemToggles.size(); i += stemTogglesPerRow)
    {
        auto stemsRow = column.removeFromTop(theme::stemsRowHeight);
        for (int j = i; j < juce::jmin(i + stemTogglesPerRow, stemToggles.size()); ++j)
            stemToggles[j]->setBounds(stemsRow.removeFromLeft(stemToggleWidth));
    }
    column.removeFromTop(groupGap);

    auto actionRow = column.removeFromTop(theme::stemsSeparateHeight);
    separateButton.setBounds(actionRow);
    cancelButton.setBounds(actionRow.removeFromRight(theme::stemsCancelWidth));
    actionRow.removeFromRight(10);
    progressBar.setBounds(actionRow.withSizeKeepingCentre(actionRow.getWidth(), theme::stemsProgressHeight));
    column.removeFromTop(10);
    statusArea = column.removeFromTop(statusHeight);

    // Live stem previews, under the progress bar and its status line.
    if (previewHeight > 0)
    {
        column.removeFromTop(theme::stemsPreviewTopGap);
        previewList.setBounds(column.removeFromTop(previewHeight));
    }
}

void StemsPanel::paint(juce::Graphics& g)
{
    g.fillAll(theme::stemsBackground);

    if (!track)
    {
        auto area = emptyArea;
        g.setColour(theme::text);
        g.setFont(theme::font(theme::stemsTitleHeight, true));
        g.drawText("Stems", area.removeFromTop(titleHeight), juce::Justification::centred, true);
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::stemsTextHeight));
        g.drawFittedText("Add a track in Studio, then come back here to split it into stems.", area,
                         juce::Justification::centredTop, 2, 1.0f);
        return;
    }

    g.setColour(theme::text);
    g.setFont(theme::font(theme::stemsTitleHeight, true));
    g.drawText("Stems", titleArea, juce::Justification::bottomLeft, true);
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::stemsTextHeight));
    g.drawText("Split a track into parts. Each stem lands on its own track, lined up with the original.", subtitleArea,
               juce::Justification::centredLeft, true);

    // The source card: the track's colour, its name and its file.
    const auto card = sourceCard.toFloat();
    g.setColour(theme::stemsCard);
    g.fillRoundedRectangle(card, theme::cornerRadius * 2.0f);
    g.setColour(theme::stemsCardOutline);
    g.drawRoundedRectangle(card.reduced(0.5f), theme::cornerRadius * 2.0f, 1.0f);
    auto inner = sourceCard.reduced(theme::stemsPadding - 4, 9);
    g.setColour(track->colour);
    g.fillRoundedRectangle(inner.removeFromLeft(5).toFloat(), 2.5f);
    inner.removeFromLeft(12);
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::stemsLabelHeight, true).withExtraKerningFactor(0.1f));
    g.drawText("TRACK", inner.removeFromTop(14), juce::Justification::centredLeft, true);
    g.setColour(theme::text);
    g.setFont(theme::font(theme::stemsTextHeight + 2.0f, true));
    g.drawText(track->name, inner.removeFromTop(20), juce::Justification::centredLeft, true);
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::stemsHintHeight));
    g.drawText(track->file.getFileName(), inner, juce::Justification::centredLeft, true);

    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::stemsLabelHeight, true).withExtraKerningFactor(0.1f));
    g.drawText("QUALITY", qualityLabel, juce::Justification::centredLeft, true);
    g.drawText("STEMS", stemsLabel, juce::Justification::centredLeft, true);

    g.setFont(theme::font(theme::stemsHintHeight));
    g.drawText(qualityHintFor(getRequest().quality), qualityHint, juce::Justification::centredLeft, true);

    if (status.isNotEmpty())
    {
        g.setColour(statusIsError ? theme::stemsError : theme::textDim);
        g.setFont(theme::font(theme::stemsHintHeight));
        g.drawText(status, statusArea, juce::Justification::centredLeft, true);
    }
}

} // namespace gedit::ui
