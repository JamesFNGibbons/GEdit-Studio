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

#include "ClipPropertyBoxes.h"

#include "Core/TimeFormat.h"
#include "UI/Detail/WarpMarkerLayout.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr double nudgeSeconds = 0.010;     // first-beat nudge
constexpr double fineNudgeSeconds = 0.001; // ... with Shift

/** "m:ss.mmm" for source times. */
juce::String formatTime(double seconds)
{
    return core::timeformat::formatMinSec(seconds, core::timeformat::Precision::milliseconds);
}

juce::String utf8(const char* s) { return juce::String::fromUTF8(s); }

} // namespace

//==============================================================================================
PropertyBox::PropertyBox(juce::String t) : title(std::move(t)) {}

void PropertyBox::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds();
    g.setColour(theme::panel);
    g.fillRect(r);

    auto titleBar = r.withHeight(titleHeight);
    g.setColour(theme::panelRaised);
    g.fillRect(titleBar);
    g.setColour(theme::text);
    g.setFont(theme::font(12.0f, true));
    g.drawText(title, titleBar.reduced(padding, 0), juce::Justification::centredLeft, true);
}

juce::Rectangle<int> PropertyBox::getContentArea() const
{
    return getLocalBounds().withTrimmedTop(titleHeight).reduced(padding, padding);
}

void PropertyBox::drawCaption(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text)
{
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.0f));
    g.drawText(text, area, juce::Justification::centredLeft, true);
}

void PropertyBox::styleButton(juce::TextButton& b)
{
    b.setColour(juce::TextButton::buttonColourId, theme::control);
    b.setColour(juce::TextButton::buttonOnColourId, theme::accent);
    b.setColour(juce::TextButton::textColourOffId, theme::text);
    b.setColour(juce::TextButton::textColourOnId, theme::textOnAccent);
    b.setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    b.setWantsKeyboardFocus(false);
}

//==============================================================================================
ClipBox::ClipBox(model::Edit& e) : PropertyBox("Clip"), edit(e)
{
    swatch.setTooltip("Clip colour");
    swatch.onColourChosen = [this](juce::Colour c)
    {
        if (clipId)
            edit.setClipColour(*clipId, c);
    };
    addAndMakeVisible(swatch);

    nameLabel.setEditable(false, true, false); // double-click to rename
    nameLabel.setFont(theme::font(12.0f));
    nameLabel.setMinimumHorizontalScale(1.0f);
    nameLabel.setTooltip("Clip name (double-click to rename)");
    nameLabel.setColour(juce::Label::textColourId, theme::text);
    nameLabel.setColour(juce::Label::backgroundColourId, theme::control);
    nameLabel.setColour(juce::Label::textWhenEditingColourId, theme::text);
    nameLabel.setColour(juce::Label::backgroundWhenEditingColourId, theme::background);
    nameLabel.setColour(juce::Label::outlineWhenEditingColourId, theme::accent);
    nameLabel.setColour(juce::TextEditor::highlightColourId, theme::accent.withAlpha(0.35f));
    nameLabel.setColour(juce::CaretComponent::caretColourId, theme::accent);
    nameLabel.setBorderSize({1, 4, 1, 4});
    nameLabel.onTextChange = [this]
    {
        if (clipId)
            edit.setClipName(*clipId, nameLabel.getText().trim());
    };
    addAndMakeVisible(nameLabel);

    gainBox.setRange(-70.0, 24.0, 0.1);
    gainBox.setDefaultValue(0.0);
    gainBox.setDragSensitivity(0.25);
    gainBox.setNumDecimalPlaces(1);
    gainBox.setSuffix(" dB");
    gainBox.setTooltip("Clip gain");
    gainBox.onValueChange = [this](double v)
    {
        if (clipId)
            edit.setClipGain(*clipId, static_cast<float>(v));
    };
    gainBox.onDragStart = [this] { edit.beginGesture("Clip Gain"); };
    gainBox.onDragEnd = [this] { edit.endGesture(); };
    addAndMakeVisible(gainBox);
}

void ClipBox::update(const model::Clip& clip)
{
    clipId = clip.id;
    swatch.setSwatchColour(clip.colour);
    if (!nameLabel.isBeingEdited())
        nameLabel.setText(clip.name, juce::dontSendNotification);
    gainBox.setValue(static_cast<double>(clip.gainDb), juce::dontSendNotification);
}

void ClipBox::paint(juce::Graphics& g)
{
    PropertyBox::paint(g);
    drawCaption(g, gainCaption, "Gain");
}

void ClipBox::resized()
{
    auto r = getContentArea();

    auto nameRow = r.removeFromTop(rowHeight);
    swatch.setBounds(nameRow.removeFromLeft(rowHeight).reduced(1));
    nameRow.removeFromLeft(4);
    nameLabel.setBounds(nameRow);

    r.removeFromTop(rowGap);
    auto gainRow = r.removeFromTop(rowHeight);
    gainCaption = gainRow.removeFromLeft(36);
    gainBox.setBounds(gainRow.removeFromLeft(72));
}

//==============================================================================================
SampleBox::SampleBox(model::Edit& e) : PropertyBox("Sample"), edit(e)
{
    // --- BPM ----------------------------------------------------------------------------------
    bpmBox.setRange(20.0, 999.0, 0.01);
    bpmBox.setDefaultValue(120.0);
    bpmBox.setDragSensitivity(0.05);
    bpmBox.setNumDecimalPlaces(2);
    bpmBox.setTooltip("Source tempo: moves the beat grid");
    bpmBox.onValueChange = [this](double v) { setSourceGrid(v, std::nullopt); };
    wrapInGesture(bpmBox, "Change Tempo");
    addAndMakeVisible(bpmBox);

    halveButton.setButtonText(utf8("\xc3\xb7"
                                   "2"));
    halveButton.setTooltip("Halve the tempo");
    halveButton.onClick = [this] { setSourceGrid(bpmBox.getValue() * 0.5, std::nullopt); };
    doubleButton.setButtonText(utf8("\xc3\x97"
                                    "2"));
    doubleButton.setTooltip("Double the tempo");
    doubleButton.onClick = [this] { setSourceGrid(bpmBox.getValue() * 2.0, std::nullopt); };

    // --- clip region --------------------------------------------------------------------------
    for (auto* box : {&startBox, &endBox})
    {
        box->setRange(0.0, 1.0);
        box->setDragSensitivity(0.01); // 10 ms per pixel, 1 ms with Shift
        box->setNumDecimalPlaces(3);
        box->formatValue = formatTime;
        box->parseText = core::timeformat::parseMinSec;
        wrapInGesture(*box, "Change Clip Region");
        addAndMakeVisible(*box);
    }
    startBox.setTooltip("Where the clip starts in the source");
    endBox.setTooltip("Where the clip ends in the source");
    startBox.onValueChange = [this](double v)
    {
        if (const auto* c = getClip())
            edit.setClipSourceRange(c->id, v, c->sourceEndSeconds);
    };
    endBox.onValueChange = [this](double v)
    {
        if (const auto* c = getClip())
            edit.setClipSourceRange(c->id, c->sourceStartSeconds, v);
    };

    // --- first downbeat -----------------------------------------------------------------------
    setFirstBeatButton.setButtonText("Set 1.1.1");
    setFirstBeatButton.setTooltip("Put the grid's first downbeat at the clip's start");
    setFirstBeatButton.onClick = [this]
    {
        if (const auto* c = getClip())
            setSourceGrid(std::nullopt, c->sourceStartSeconds);
    };
    nudgeLeftButton.setButtonText(utf8("\xe2\x97\x80"));
    nudgeLeftButton.setTooltip("Nudge the grid earlier by 10 ms (Shift: 1 ms)");
    nudgeLeftButton.onClick = [this] { nudgeFirstBeat(-1.0); };
    nudgeRightButton.setButtonText(utf8("\xe2\x96\xb6"));
    nudgeRightButton.setTooltip("Nudge the grid later by 10 ms (Shift: 1 ms)");
    nudgeRightButton.onClick = [this] { nudgeFirstBeat(1.0); };

    for (auto* b : {&halveButton, &doubleButton, &setFirstBeatButton, &nudgeLeftButton, &nudgeRightButton})
    {
        styleButton(*b);
        addAndMakeVisible(*b);
    }
    halveButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    doubleButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    nudgeLeftButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    nudgeRightButton.setConnectedEdges(juce::Button::ConnectedOnLeft);

    addChildComponent(keyChip); // shown once the file's key is known
}

void SampleBox::wrapInGesture(NumberBox& box, const juce::String& name)
{
    box.onDragStart = [this, name] { edit.beginGesture(name); };
    box.onDragEnd = [this] { edit.endGesture(); };
}

const model::Clip* SampleBox::getClip() const { return clipId ? edit.findClip(*clipId) : nullptr; }

const model::Source* SampleBox::getSource() const
{
    const auto* clip = getClip();
    return clip != nullptr ? edit.findSourceOfClip(*clip) : nullptr;
}

void SampleBox::setSourceGrid(std::optional<double> bpm, std::optional<double> firstBeatSeconds)
{
    const auto* source = getSource();
    if (source == nullptr)
        return;
    // A source of unknown tempo starts from the project's.
    const auto currentBpm = source->bpm > 0.0 ? source->bpm : edit.getBeatGrid().getBpm();
    edit.setSourceGrid(source->id, bpm.value_or(currentBpm),
                       firstBeatSeconds.value_or(edit.getSourceGrid(*source).getFirstBeatSeconds()));
}

void SampleBox::nudgeFirstBeat(double direction)
{
    const auto step = juce::ModifierKeys::currentModifiers.isShiftDown() ? fineNudgeSeconds : nudgeSeconds;
    if (const auto* source = getSource())
        setSourceGrid(std::nullopt, edit.getSourceGrid(*source).getFirstBeatSeconds() + direction * step);
}

void SampleBox::update(const model::Clip& clip, const SourceInfo& info)
{
    clipId = clip.id;

    const auto* source = edit.findSourceOfClip(clip);
    const auto length = source != nullptr ? source->lengthSeconds : 0.0;
    fileName = source != nullptr ? source->file.getFileName() : juce::String();

    juce::StringArray facts;
    if (info.sampleRate > 0.0)
        facts.add(juce::String(info.sampleRate / 1000.0, 1) + " kHz");
    if (info.numChannels > 0)
        facts.add(info.numChannels == 1   ? "Mono"
                  : info.numChannels == 2 ? "Stereo"
                                          : juce::String(info.numChannels) + " ch");
    facts.add(core::timeformat::formatMinSec(length));
    infoText = facts.joinIntoString(utf8("  \xc2\xb7  "));

    if (source != nullptr)
        keyChip.setKey(source->key, source->keyConfidence);
    else
        keyChip.setKey(std::nullopt, 0.0);
    layoutFileRow();

    const auto bpm = source != nullptr && source->bpm > 0.0 ? source->bpm : edit.getBeatGrid().getBpm();
    bpmBox.setValue(bpm, juce::dontSendNotification);

    startBox.setRange(0.0, length);
    endBox.setRange(0.0, length);
    startBox.setValue(clip.sourceStartSeconds, juce::dontSendNotification);
    endBox.setValue(clip.sourceEndSeconds, juce::dontSendNotification);

    repaint();
}

void SampleBox::paint(juce::Graphics& g)
{
    PropertyBox::paint(g);

    g.setColour(theme::text);
    g.setFont(theme::font(12.0f));
    g.drawText(fileName, fileNameArea, juce::Justification::centredLeft, true);

    g.setColour(theme::textDim);
    g.setFont(theme::font(11.0f));
    g.drawText(infoText, infoRow, juce::Justification::centredLeft, true);

    drawCaption(g, bpmCaption, "BPM");
    drawCaption(g, startCaption, "Start");
    drawCaption(g, endCaption, "End");
}

void SampleBox::layoutFileRow()
{
    fileNameArea = fileRow;
    if (!keyChip.hasKey())
        return;
    auto row = fileRow;
    const auto chipWidth = juce::jmin(keyChip.getPreferredWidth(), row.getWidth() / 2);
    keyChip.setBounds(row.removeFromRight(chipWidth).withSizeKeepingCentre(chipWidth, theme::keyChipHeight));
    row.removeFromRight(4);
    fileNameArea = row;
}

void SampleBox::resized()
{
    auto r = getContentArea();

    fileRow = r.removeFromTop(rowHeight);
    layoutFileRow();
    infoRow = r.removeFromTop(14);
    r.removeFromTop(rowGap);

    constexpr int captionWidth = 32;

    auto bpmRow = r.removeFromTop(rowHeight);
    bpmCaption = bpmRow.removeFromLeft(captionWidth);
    bpmBox.setBounds(bpmRow.removeFromLeft(64));
    bpmRow.removeFromLeft(4);
    halveButton.setBounds(bpmRow.removeFromLeft(28));
    doubleButton.setBounds(bpmRow.removeFromLeft(28));
    r.removeFromTop(rowGap);

    auto rangeRow = r.removeFromTop(rowHeight);
    startCaption = rangeRow.removeFromLeft(captionWidth);
    startBox.setBounds(rangeRow.removeFromLeft(64));
    rangeRow.removeFromLeft(6);
    endCaption = rangeRow.removeFromLeft(24);
    endBox.setBounds(rangeRow.removeFromLeft(64));
    r.removeFromTop(rowGap);

    auto beatRow = r.removeFromTop(rowHeight);
    beatRow.removeFromLeft(captionWidth);
    setFirstBeatButton.setBounds(beatRow.removeFromLeft(64));
    beatRow.removeFromLeft(4);
    nudgeLeftButton.setBounds(beatRow.removeFromLeft(28));
    nudgeRightButton.setBounds(beatRow.removeFromLeft(28));
}

//==============================================================================================
WarpBox::WarpBox(model::Edit& e, model::EditorState& s)
    : PropertyBox("Warp / Pitch"),
      edit(e),
      editorState(s),
      keyChip(KeyChip::Style::full)
{
    // --- warp ---------------------------------------------------------------------------------
    warpButton.setButtonText("Warp");
    warpButton.setClickingTogglesState(true);
    warpButton.setTooltip("Warp: stretch the clip to the project tempo, so it stays in time when the tempo "
                          "changes. Off: it plays at its original speed");
    warpButton.onClick = [this]
    {
        if (clipId)
            edit.setClipWarp(*clipId, warpButton.getToggleState());
    };

    // --- pitch --------------------------------------------------------------------------------
    transposeBox.setRange(-model::Clip::maxTransposeSemitones, model::Clip::maxTransposeSemitones, 1.0);
    transposeBox.setDefaultValue(0.0);
    transposeBox.setDragSensitivity(0.1);
    transposeBox.setNumDecimalPlaces(0);
    transposeBox.setSuffix(" st");
    transposeBox.setTooltip("Transpose the clip in semitones (double-click to reset)");
    transposeBox.onValueChange = [this](double v)
    {
        if (clipId)
            edit.setClipTranspose(*clipId, juce::roundToInt(v));
    };
    wrapInGesture(transposeBox, "Transpose Clip");

    centsBox.setRange(-model::Clip::maxCents, model::Clip::maxCents, 1.0);
    centsBox.setDefaultValue(0.0);
    centsBox.setDragSensitivity(0.25);
    centsBox.setNumDecimalPlaces(0);
    centsBox.setSuffix(" ct");
    centsBox.setTooltip("Fine-tune the clip in cents, hundredths of a semitone (double-click to reset)");
    centsBox.onValueChange = [this](double v)
    {
        if (clipId)
            edit.setClipCents(*clipId, juce::roundToInt(v));
    };
    wrapInGesture(centsBox, "Detune Clip");

    formantsButton.setButtonText("Formants");
    formantsButton.setClickingTogglesState(true);
    formantsButton.setTooltip("Preserve formants: keep voices sounding natural when the pitch moves");
    formantsButton.onClick = [this]
    {
        if (clipId)
            edit.setClipPreserveFormants(*clipId, formantsButton.getToggleState());
    };

    // --- warp markers (issue #34) -----------------------------------------------------------------
    autoWarpButton.setButtonText("Auto-Warp");
    autoWarpButton.setTooltip("Auto-Warp: lock a drifting recording (a live drummer, vinyl speed drift) to the grid "
                              "with a warp marker on every bar's detected downbeat. Right-click the sample editor "
                              "for a marker on every beat");
    autoWarpButton.onClick = [this]
    {
        if (clipId)
            WarpMarkerLayout::autoWarp(edit, editorState, *clipId, edit.getBeatGrid().getBeatsPerBar());
    };

    clearMarkersButton.setButtonText("Clear");
    clearMarkersButton.setTooltip("Clear the clip's warp markers: it goes back to a steady stretch from its "
                                  "original tempo");
    clearMarkersButton.onClick = [this]
    {
        if (clipId)
            edit.clearWarpMarkers(*clipId);
    };

    for (auto* b : {&warpButton, &formantsButton, &autoWarpButton, &clearMarkersButton})
    {
        styleButton(*b);
        addAndMakeVisible(*b);
    }
    addAndMakeVisible(transposeBox);
    addAndMakeVisible(centsBox);
    addChildComponent(keyChip); // shown once the source's key is known
}

void WarpBox::wrapInGesture(NumberBox& box, const juce::String& name)
{
    box.onDragStart = [this, name] { edit.beginGesture(name); };
    box.onDragEnd = [this] { edit.endGesture(); };
}

void WarpBox::update(const model::Clip& clip)
{
    clipId = clip.id;
    const auto* source = edit.findSourceOfClip(clip);
    const auto bpm = source != nullptr ? source->bpm : 0.0;

    warpButton.setToggleState(clip.warp, juce::dontSendNotification);
    formantsButton.setToggleState(clip.preserveFormants, juce::dontSendNotification);
    transposeBox.setValue(clip.transposeSemitones, juce::dontSendNotification);
    centsBox.setValue(clip.cents, juce::dontSendNotification);

    originalTempo = bpm > 0.0 ? juce::String(bpm, 2) + " BPM" : juce::String("tempo unknown");
    warpButton.setTooltip(bpm > 0.0 ? "Warp: stretch the clip from its original " + juce::String(bpm, 2) +
                                          " BPM to the project tempo. Off: it plays at its original speed"
                                    : "Warp: stretch the clip to the project tempo once its file's tempo is "
                                      "known (set it in the Sample box)");

    // Warp markers: Auto-Warp needs the source's tempo; the count says "(off)" while the clip is unwarped.
    autoWarpButton.setEnabled(bpm > 0.0);
    clearMarkersButton.setEnabled(!clip.warpMarkers.empty());
    const auto count = static_cast<int>(clip.warpMarkers.size());
    markerCount = count == 0
                      ? juce::String("no markers")
                      : juce::String(count) + (count == 1 ? " marker" : " markers") + (clip.warp ? "" : " (off)");

    // The key it plays in: the detected key moved by the transposition (cents round to the nearest
    // semitone).
    if (source != nullptr && source->key)
        keyChip.setKey(source->key->transposedBy(static_cast<int>(std::lround(clip.getTransposition()))),
                       source->keyConfidence);
    else
        keyChip.setKey(std::nullopt, 0.0);
    keyChip.setVisible(keyChip.hasKey());
    resized();
    repaint();
}

void WarpBox::paint(juce::Graphics& g)
{
    PropertyBox::paint(g);

    g.setColour(theme::textDim);
    g.setFont(theme::font(11.0f));
    g.drawText(originalTempo, tempoArea, juce::Justification::centredLeft, true);

    drawCaption(g, transposeCaption, "Transp");
    drawCaption(g, centsCaption, "Detune");
    drawCaption(g, keyCaption, "Key");
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.0f));
    g.drawText(markerCount, markerCountArea, juce::Justification::centredLeft, true);
    if (!keyChip.hasKey())
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(11.0f));
        g.drawText("not detected", keyArea, juce::Justification::centredLeft, true);
    }
}

void WarpBox::resized()
{
    auto r = getContentArea();
    constexpr int captionWidth = 44;

    auto warpRow = r.removeFromTop(rowHeight);
    warpButton.setBounds(warpRow.removeFromLeft(48));
    warpRow.removeFromLeft(6);
    tempoArea = warpRow;
    r.removeFromTop(rowGap);

    auto transposeRow = r.removeFromTop(rowHeight);
    transposeCaption = transposeRow.removeFromLeft(captionWidth);
    transposeBox.setBounds(transposeRow.removeFromLeft(64));
    transposeRow.removeFromLeft(6);
    formantsButton.setBounds(transposeRow.removeFromLeft(72));
    r.removeFromTop(rowGap);

    auto centsRow = r.removeFromTop(rowHeight);
    centsCaption = centsRow.removeFromLeft(captionWidth);
    centsBox.setBounds(centsRow.removeFromLeft(64));
    r.removeFromTop(rowGap);

    auto markersRow = r.removeFromTop(rowHeight);
    autoWarpButton.setBounds(markersRow.removeFromLeft(70));
    markersRow.removeFromLeft(4);
    clearMarkersButton.setBounds(markersRow.removeFromLeft(44));
    markersRow.removeFromLeft(6);
    markerCountArea = markersRow;
    r.removeFromTop(rowGap);

    auto keyRow = r.removeFromTop(rowHeight);
    keyCaption = keyRow.removeFromLeft(captionWidth);
    keyArea = keyRow;
    if (keyChip.hasKey())
    {
        const auto chipWidth = juce::jmin(keyChip.getPreferredWidth(), keyRow.getWidth());
        keyChip.setBounds(keyRow.removeFromLeft(chipWidth).withSizeKeepingCentre(chipWidth, theme::keyChipHeight));
    }
}

} // namespace gedit::ui
