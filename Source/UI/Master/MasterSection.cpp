/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include "UI/Master/MasterSection.h"

#include "Engine/AudioEngine.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr int sectionTitleHeight = 28;
constexpr int rowGap = 10;
constexpr int buttonHeight = 28;
constexpr int targetRowHeight = 26;
constexpr int summaryLineHeight = 20;
constexpr int abButtonsHeight = 30;  // Original / Mastered
constexpr int abControlsHeight = 22; // Level-matched, Reset

juce::String formatSigned(double value, const char* unit)
{
    const auto text = juce::String(std::abs(value), 1);
    return (value < -0.05 ? juce::String::fromUTF8("\xe2\x88\x92") + text : text) + " " + unit;
}
} // namespace

MasterSection::MasterSection(model::Edit& e, engine::AudioEngine& ae, core::JobQueue& q)
    : edit(e),
      engine(ae),
      jobs(q),
      waveform(e, ae),
      originalButton("Original", theme::abOriginal),
      masteredButton("Mastered", theme::abMastered),
      levelMatchButton("Level-matched", theme::abOriginal),
      controls(e, ae)
{
    setOpaque(true);
    addAndMakeVisible(controls);

    addAndMakeVisible(waveform);
    addAndMakeVisible(history);
    addAndMakeVisible(gainReduction);

    // A/B: Original plays the mix without the master devices, turned to the mastered loudness.
    originalButton.setTooltip("Play the Original mix, without the master devices (level-matched to the mastered "
                              "one when Level-matched is on). Undoable like any other change.");
    masteredButton.setTooltip("Play the Mastered mix, through the master devices.");
    originalButton.onClick = [this]
    {
        if (!edit.getMaster().chainBypassed)
            edit.setMasterChainBypassed(true);
    };
    masteredButton.onClick = [this]
    {
        if (edit.getMaster().chainBypassed)
            edit.setMasterChainBypassed(false);
    };
    levelMatchButton.setTooltip("Level-matched: while comparing, turn the Original to the Mastered loudness so "
                                "the comparison is about tone and dynamics, not volume.");
    levelMatchButton.setClickingTogglesState(false);
    levelMatchButton.onClick = [this]
    {
        engine.setLevelMatchEnabled(!engine.isLevelMatchEnabled());
        updateButtons();
    };
    resetButton.setTooltip("Start measuring the loudness again (from the next sound that plays).");
    resetButton.onClick = [this]
    {
        engine.resetMasterMeters();
        history.clear();
    };
    for (auto* b : {static_cast<juce::Component*>(&originalButton), static_cast<juce::Component*>(&masteredButton),
                    static_cast<juce::Component*>(&levelMatchButton), static_cast<juce::Component*>(&resetButton)})
    {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    }

    // The assistant.
    for (const auto& info : engine::MasteringAssistant::getStyles())
    {
        auto* button = styleButtons.add(new ToggleTextButton(info.name, theme::accent));
        button->setTooltip(juce::String(info.name) + ": " + info.description);
        button->setClickingTogglesState(false);
        button->setWantsKeyboardFocus(false);
        const auto s = info.style;
        button->onClick = [this, s] { chooseStyle(s); };
        addAndMakeVisible(button);
    }

    targetLufs.setRange(-30.0, -4.0, 0.1);
    targetLufs.setNumDecimalPlaces(1);
    targetLufs.setDragSensitivity(0.05);
    targetLufs.setSuffix(" LUFS");
    targetLufs.setTooltip("Target integrated loudness. Drag or type; double-click for the style's default. "
                          "Streaming services play at about -14 LUFS, club masters sit nearer -8.");
    targetLufs.setDoubleClickResets(true);
    targetLufs.onValueChange = [this](double) { updateTargets(); };
    addAndMakeVisible(targetLufs);

    targetTruePeak.setRange(-6.0, 0.0, 0.1);
    targetTruePeak.setNumDecimalPlaces(1);
    targetTruePeak.setDragSensitivity(0.02);
    targetTruePeak.setSuffix(" dBTP");
    targetTruePeak.setTooltip("True-peak ceiling: the limiter keeps inter-sample peaks below this. -1 dBTP is "
                              "safe for streaming encoders.");
    targetTruePeak.setDoubleClickResets(true);
    targetTruePeak.onValueChange = [this](double) { updateTargets(); };
    addAndMakeVisible(targetTruePeak);

    analyseButton.setTooltip("Render the mix, analyse its tone, dynamics, stereo image and loudness, and suggest a "
                             "master chain for the style. Nothing changes until you apply it.");
    analyseButton.onClick = [this]
    {
        if (analysisJob != 0)
            cancelAnalysis();
        else
            analyse();
    };
    applyButton.setTooltip("Put the suggested chain on the master (one undo step). Fine-tune it in the device view.");
    applyButton.onClick = [this] { applySuggestion(); };
    showDevicesButton.setTooltip("Show the master chain in the Studio's device view.");
    showDevicesButton.onClick = [this]
    {
        if (onShowDevices)
            onShowDevices();
    };
    addChainButton.setTooltip("Start with a neutral mastering chain (EQ, Compressor, Multiband, Width, Saturation, "
                              "Limiter) on the master.");
    addChainButton.onClick = [this]
    { edit.setChain(model::ChainTarget::master(), engine::mastering::defaultMasterChain(), "Add Mastering Chain"); };
    for (auto* b : {&analyseButton, &applyButton, &showDevicesButton, &addChainButton})
    {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    }

    chooseStyle(engine::MasteringStyle::streaming);
    edit.addListener(this);
    updateButtons();
}

MasterSection::~MasterSection()
{
    edit.removeListener(this);
    if (analysisJob != 0)
        jobs.cancel(analysisJob);
}

void MasterSection::editChanged() { updateButtons(); }

void MasterSection::visibilityChanged()
{
    controls.setActive(isShowing());
    waveform.showingChanged();
    if (isShowing())
        startTimerHz(theme::loudnessRefreshHz);
    else
        stopTimer();
}

void MasterSection::timerCallback()
{
    meters = engine.getMasterMeters();
    gainReduction.setReduction(meters.gainReductionDb);
    // The history moves at its own (slower) rate.
    constexpr int ticksPerPoint = juce::jmax(1, theme::loudnessRefreshHz / theme::loudnessHistoryRateHz);
    if (engine.isPlaying() && ++historyTick >= ticksPerPoint)
    {
        historyTick = 0;
        history.push(meters.mastered.shortTermLufs, meters.original.shortTermLufs);
    }
    repaint(getReadoutArea());
}

void MasterSection::chooseStyle(engine::MasteringStyle s)
{
    style = s;
    const auto& info = engine::MasteringAssistant::getStyleInfo(s);
    targetLufs.setDefaultValue(static_cast<double>(info.target.lufs));
    targetTruePeak.setDefaultValue(static_cast<double>(info.target.truePeakDb));
    targetLufs.setValue(static_cast<double>(info.target.lufs), juce::dontSendNotification);
    targetTruePeak.setValue(static_cast<double>(info.target.truePeakDb), juce::dontSendNotification);
    int i = 0;
    for (const auto& styleInfo : engine::MasteringAssistant::getStyles())
        styleButtons[i++]->setToggleState(styleInfo.style == s, juce::dontSendNotification);
    updateTargets();
}

engine::MasteringTarget MasterSection::getTarget() const
{
    return {static_cast<float>(targetLufs.getValue()), static_cast<float>(targetTruePeak.getValue())};
}

void MasterSection::updateTargets()
{
    history.setTargetLufs(getTarget().lufs);
    repaint();
}

void MasterSection::updateButtons()
{
    const bool bypassed = edit.getMaster().chainBypassed;
    const bool hasChain = !edit.getMaster().devices.isEmpty();
    originalButton.setToggleState(bypassed, juce::dontSendNotification);
    masteredButton.setToggleState(!bypassed, juce::dontSendNotification);
    originalButton.setEnabled(hasChain);
    masteredButton.setEnabled(hasChain);
    levelMatchButton.setToggleState(engine.isLevelMatchEnabled(), juce::dontSendNotification);
    addChainButton.setVisible(!hasChain && suggestion == nullptr);
    applyButton.setEnabled(suggestion != nullptr && suggestion->ready && analysisJob == 0);
    applyButton.setButtonText(suggestionApplied ? "Applied" : "Apply to Master");
    analyseButton.setButtonText(analysisJob != 0 ? "Cancel" : "Analyse & Suggest");
    analyseButton.setEnabled(analysisJob != 0 || !edit.getTracks().empty());
    resized();
    repaint();
}

void MasterSection::analyse()
{
    auto playback = engine.getPlaybackAudio();
    if (playback.snapshot == nullptr)
        return;

    engine::MasteringRequest request;
    request.sampleRate = 0.0;
    for (const auto& audio : playback.audio)
        if (audio != nullptr && audio->sampleRate > 0.0)
        {
            request.sampleRate = audio->sampleRate;
            break;
        }
    if (request.sampleRate <= 0.0)
    {
        status = "There's no audio to analyse yet.";
        repaint();
        return;
    }
    request.snapshot = std::move(playback.snapshot);
    request.audio = std::move(playback.audio);
    request.style = style;
    request.target = getTarget();

    auto job = std::make_unique<engine::MasteringAssistantJob>(std::move(request));
    auto result = job->getSuggestion();
    suggestion = nullptr;
    suggestionApplied = false;
    progress = 0.0;
    status = "Rendering the mix...";

    juce::Component::SafePointer<MasterSection> safe(this);
    analysisJob = jobs.add(
        std::move(job),
        [safe, result](const juce::Result& outcome)
        {
            if (safe == nullptr)
                return;
            safe->analysisJob = 0;
            if (core::Job::isCancelledResult(outcome))
                safe->status = {};
            else if (outcome.failed())
                safe->status = "Couldn't analyse the mix: " + outcome.getErrorMessage();
            else if (result != nullptr && result->ready)
            {
                safe->suggestion = result;
                safe->status = {};
            }
            safe->updateButtons();
        },
        [safe](double fraction, const juce::String& text)
        {
            if (safe == nullptr)
                return;
            safe->progress = fraction;
            if (text.isNotEmpty())
                safe->status = text;
            safe->repaint(safe->getSideArea());
        });
    updateButtons();
}

void MasterSection::cancelAnalysis()
{
    if (analysisJob != 0)
        jobs.cancel(analysisJob);
}

void MasterSection::applySuggestion()
{
    if (suggestion == nullptr || !suggestion->ready)
        return;
    edit.setChain(model::ChainTarget::master(), suggestion->chain, "Apply Mastering");
    if (edit.getMaster().chainBypassed)
        edit.setMasterChainBypassed(false); // hear what was applied
    suggestionApplied = true;
    updateButtons();
}

// --- layout -----------------------------------------------------------------------------------
juce::Rectangle<int> MasterSection::getSideArea() const
{
    return getLocalBounds().reduced(theme::masterPadding).removeFromRight(theme::masterSideWidth);
}

juce::Rectangle<int> MasterSection::getReadoutArea() const
{
    auto main = getLocalBounds().reduced(theme::masterPadding);
    main.removeFromRight(theme::masterSideWidth + theme::masterPadding);
    main.removeFromTop(sectionTitleHeight);
    return main.removeFromTop(theme::masterReadoutHeight);
}

juce::Rectangle<int> MasterSection::getCentreArea() const
{
    auto main = getLocalBounds().reduced(theme::masterPadding);
    main.removeFromRight(theme::masterSideWidth + theme::masterPadding);
    main.removeFromTop(sectionTitleHeight + theme::masterReadoutHeight + rowGap);
    return main;
}

juce::Rectangle<int> MasterSection::getAbArea() const
{
    auto lower = getCentreArea().removeFromBottom(theme::masterHistoryHeight);
    return lower.removeFromLeft(juce::jmin(lower.getWidth() / 2, theme::masterAbWidth));
}

juce::Rectangle<int> MasterSection::getSummaryArea() const { return getSideLayout().summary; }

MasterSection::SideLayout MasterSection::getSideLayout() const
{
    auto side = getSideArea();
    // Below the title, styles, targets and the analyse button.
    const auto styleRows = (styleButtons.size() + 1) / 2;
    side.removeFromTop(sectionTitleHeight + styleRows * (theme::masterStyleButtonHeight + 4) + rowGap +
                       targetRowHeight * 2 + rowGap + buttonHeight + rowGap);

    // The summary gets what the device controls can spare, within a few lines either way.
    const auto spare = side.getHeight() - (buttonHeight + 2 * rowGap) - theme::masterControlsMinHeight;
    const auto summaryHeight = juce::jlimit(summaryLineHeight * 3, summaryLineHeight * 8, spare);

    SideLayout layout;
    layout.summary = side.removeFromTop(summaryHeight);
    side.removeFromTop(rowGap);
    layout.buttons = side.removeFromTop(buttonHeight);
    side.removeFromTop(rowGap);
    layout.controls = side;
    return layout;
}

void MasterSection::resized()
{
    // Centre column: the readouts on top (painted), the waveform (large), then the A/B controls and the
    // loudness history (smaller).
    auto centre = getCentreArea();
    auto lower = centre.removeFromBottom(theme::masterHistoryHeight);
    centre.removeFromBottom(rowGap);
    waveform.setBounds(centre);
    waveform.setVisible(centre.getHeight() >= theme::masterWaveMinHeight);

    auto abArea = getAbArea();
    lower.removeFromLeft(abArea.getWidth() + rowGap);
    gainReduction.setBounds(lower.removeFromRight(theme::masterGainReductionWidth));
    lower.removeFromRight(6);
    history.setBounds(lower);

    auto abButtons = abArea.removeFromTop(abButtonsHeight);
    originalButton.setBounds(abButtons.removeFromLeft(abButtons.getWidth() / 2));
    masteredButton.setBounds(abButtons);
    abArea.removeFromTop(4);
    auto abControls = abArea.removeFromTop(abControlsHeight);
    levelMatchButton.setBounds(abControls.removeFromLeft(110));
    abControls.removeFromLeft(6);
    resetButton.setBounds(abControls.removeFromLeft(60));

    // The assistant column.
    auto side = getSideArea();
    side.removeFromTop(sectionTitleHeight);
    const auto columnWidth = (side.getWidth() - 4) / 2;
    for (int i = 0; i < styleButtons.size(); i += 2)
    {
        auto row = side.removeFromTop(theme::masterStyleButtonHeight);
        styleButtons[i]->setBounds(row.removeFromLeft(columnWidth));
        if (i + 1 < styleButtons.size())
            styleButtons[i + 1]->setBounds(row.removeFromRight(columnWidth));
        side.removeFromTop(4);
    }
    side.removeFromTop(rowGap);
    targetLufs.setBounds(side.removeFromTop(targetRowHeight).removeFromRight(120).reduced(0, 2));
    targetTruePeak.setBounds(side.removeFromTop(targetRowHeight).removeFromRight(120).reduced(0, 2));
    side.removeFromTop(rowGap);
    analyseButton.setBounds(side.removeFromTop(buttonHeight));
    side.removeFromTop(rowGap);

    const auto layout = getSideLayout();
    auto bottom = layout.buttons;
    applyButton.setBounds(bottom.removeFromLeft(bottom.getWidth() / 2 - 2));
    showDevicesButton.setBounds(bottom.removeFromRight(bottom.getWidth() - 4));
    addChainButton.setBounds(layout.summary.withTrimmedTop(juce::jmax(0, layout.summary.getHeight() - buttonHeight)));
    controls.setBounds(layout.controls);
}

// --- painting ---------------------------------------------------------------------------------
void MasterSection::paint(juce::Graphics& g)
{
    g.fillAll(theme::masterBackground);

    auto main = getLocalBounds().reduced(theme::masterPadding);
    main.removeFromRight(theme::masterSideWidth + theme::masterPadding);
    g.setColour(theme::text);
    g.setFont(theme::font(16.0f, true));
    g.drawText("Master", main.removeFromTop(sectionTitleHeight), juce::Justification::centredLeft, false);
    paintReadouts(g, getReadoutArea());

    // The A/B controls' note, under them: how much the Original is turned while level-matched.
    const auto note = getAbArea().withTrimmedTop(abButtonsHeight + 4 + abControlsHeight + 4);
    if (edit.getMaster().devices.isEmpty())
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::loudnessSmallFontHeight));
        g.drawFittedText("The master has no devices yet: analyse the mix for a suggestion, or add a mastering chain.",
                         note, juce::Justification::topLeft, 3);
    }
    else if (engine.isLevelMatchEnabled() && edit.getMaster().chainBypassed)
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::loudnessSmallFontHeight));
        g.drawFittedText("Original turned " + formatSigned(static_cast<double>(meters.levelMatchDb), "dB") +
                             " to match the master",
                         note, juce::Justification::topLeft, 2);
    }

    // The assistant column.
    auto side = getSideArea();
    g.setColour(theme::panel);
    g.fillRoundedRectangle(side.expanded(8).toFloat(), theme::cornerRadius * 2.0f);
    g.setColour(theme::text);
    g.setFont(theme::font(14.0f, true));
    g.drawText("Mastering Assistant", side.removeFromTop(sectionTitleHeight), juce::Justification::centredLeft, false);

    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::loudnessSmallFontHeight));
    g.drawText("Target loudness", targetLufs.getBounds().withX(side.getX()).withRight(targetLufs.getX() - 6),
               juce::Justification::centredLeft, false);
    g.drawText("True-peak ceiling", targetTruePeak.getBounds().withX(side.getX()).withRight(targetTruePeak.getX() - 6),
               juce::Justification::centredLeft, false);

    paintSummary(g, getSummaryArea());
}

void MasterSection::paintReadouts(juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour(theme::loudnessBed);
    g.fillRoundedRectangle(area.toFloat(), theme::cornerRadius * 2.0f);
    const auto target = getTarget();
    const auto& m = meters.mastered;

    struct Readout
    {
        const char* label;
        float value;
        const char* unit;
        juce::Colour colour;
        bool big;
        juce::String targetText;
    };
    const auto lufsColour = [&](float v) { return loudness::colourFor(v, target.lufs, false); };
    const Readout readouts[] = {
        {"INTEGRATED", m.integratedLufs, "LUFS", lufsColour(m.integratedLufs), true,
         "target " + loudness::formatLufs(target.lufs)},
        {"SHORT-TERM", m.shortTermLufs, "LUFS", lufsColour(m.shortTermLufs), false, {}},
        {"MOMENTARY", m.momentaryLufs, "LUFS", theme::loudnessValue, false, {}},
        {"TRUE PEAK", m.truePeakDb, "dBTP", loudness::colourFor(m.truePeakDb, target.truePeakDb, true), true,
         "ceiling " + loudness::formatLufs(target.truePeakDb)},
        {"RANGE", m.loudnessRange, "LU", theme::loudnessValue, false, {}},
    };

    auto row = area.reduced(14, 10);
    // Big readouts take twice the width of the small ones.
    const auto unitWidth = row.getWidth() / 7;
    for (const auto& r : readouts)
    {
        auto cell = row.removeFromLeft(unitWidth * (r.big ? 2 : 1));
        g.setColour(theme::loudnessUnit);
        g.setFont(theme::font(theme::loudnessLabelFontHeight, true).withExtraKerningFactor(0.08f));
        g.drawText(r.label, cell.removeFromTop(14), juce::Justification::centredLeft, false);

        const auto isRange = juce::String(r.unit) == "LU";
        const auto text = isRange ? (std::isfinite(r.value) && r.value > 0.0f ? juce::String(r.value, 1)
                                                                              : juce::String::fromUTF8("\xe2\x80\x94"))
                                  : loudness::formatLufs(r.value);
        const auto height = r.big ? theme::loudnessBigFontHeight : theme::loudnessMediumFontHeight;
        auto valueRow = cell.removeFromTop(juce::roundToInt(height) + 6);
        g.setColour(r.colour);
        g.setFont(theme::monoFont(height));
        const auto valueWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text)) + 4;
        g.drawText(text, valueRow.removeFromLeft(valueWidth), juce::Justification::bottomLeft, false);
        g.setColour(theme::loudnessUnit);
        g.setFont(theme::font(theme::loudnessSmallFontHeight));
        g.drawText(r.unit, valueRow.withTrimmedLeft(3), juce::Justification::bottomLeft, false);

        if (r.targetText.isNotEmpty())
        {
            g.setColour(theme::loudnessTarget);
            g.setFont(theme::font(theme::loudnessLabelFontHeight));
            g.drawText(r.targetText, cell.removeFromTop(14), juce::Justification::centredLeft, false);
        }
    }
}

void MasterSection::paintSummary(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (analysisJob != 0)
    {
        // Progress bar and what the job is doing.
        auto bar = area.removeFromTop(6).toFloat();
        g.setColour(theme::loudnessBed);
        g.fillRoundedRectangle(bar, 3.0f);
        g.setColour(theme::accent);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * static_cast<float>(juce::jlimit(0.0, 1.0, progress))),
                               3.0f);
        area.removeFromTop(6);
    }
    if (status.isNotEmpty())
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::loudnessSmallFontHeight));
        g.drawFittedText(status, area.removeFromTop(summaryLineHeight * 2), juce::Justification::topLeft, 2);
    }
    if (suggestion == nullptr || !suggestion->ready)
    {
        if (analysisJob == 0 && status.isEmpty())
        {
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::loudnessSmallFontHeight));
            g.drawFittedText("Pick a style and a target, then Analyse & Suggest. The assistant listens to the whole "
                             "mix and proposes small, explained moves.",
                             area.removeFromTop(summaryLineHeight * 3), juce::Justification::topLeft, 3);
        }
        return;
    }

    g.setColour(theme::text);
    g.setFont(theme::font(theme::loudnessSmallFontHeight, true));
    g.drawText("Suggested", area.removeFromTop(summaryLineHeight), juce::Justification::centredLeft, false);
    g.setFont(theme::font(theme::loudnessSmallFontHeight));
    for (const auto& line : suggestion->summary)
    {
        if (area.getHeight() < summaryLineHeight)
            break;
        auto row = area.removeFromTop(summaryLineHeight);
        g.setColour(theme::assistantSummaryBullet);
        g.fillEllipse(static_cast<float>(row.getX()) + 2.0f, static_cast<float>(row.getCentreY()) - 2.0f, 4.0f, 4.0f);
        g.setColour(theme::text);
        g.drawFittedText(line, row.withTrimmedLeft(12), juce::Justification::centredLeft, 1, 0.85f);
    }
}

} // namespace gedit::ui
