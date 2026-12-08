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

#include "UI/Restore/RestoreView.h"

#include "UI/Restore/RestoreText.h"
#include "UI/Theme.h"

#include <initializer_list>
#include <utility>

namespace gedit::ui
{

namespace
{
constexpr int modeRadioGroup = 4401;
constexpr int modeColumns = 2;
constexpr int numCards = 9; // assessment, mode, five modules, preview, apply
constexpr int powerWidth = 30;
constexpr int analyseWidth = 66;
constexpr int cancelWidth = 58;
constexpr int actionHeight = 24;
constexpr int percentHeight = 12;
constexpr int smallGap = 4;

juce::String formatTime(double seconds)
{
    const auto total = juce::jmax(0, juce::roundToInt(seconds));
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}

juce::Colour scoreColour(float score)
{
    return score >= 70.0f   ? theme::restoreScoreGood
           : score >= 50.0f ? theme::restoreScoreFair
                            : theme::restoreScorePoor;
}

juce::Colour severityColour(FindingSeverity severity)
{
    switch (severity)
    {
        case FindingSeverity::major: return theme::restoreScorePoor;
        case FindingSeverity::minor: return theme::restoreScoreFair;
        case FindingSeverity::info: return theme::restoreSeverityInfo;
    }
    return theme::restoreSeverityInfo;
}

/** The body of a card: below its header, inside its padding. */
juce::Rectangle<int> bodyOf(juce::Rectangle<int> card)
{
    return card.withTrimmedTop(theme::restoreCardHeaderHeight).reduced(theme::restoreCardPadding);
}

/** The header strip of a card, inside its side padding. */
juce::Rectangle<int> headerOf(juce::Rectangle<int> card)
{
    return card.withHeight(theme::restoreCardHeaderHeight).reduced(theme::restoreCardPadding, 0);
}

void styleAccent(juce::TextButton& b)
{
    b.setColour(juce::TextButton::buttonColourId, theme::accent);
    b.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);
}

void styleToggle(juce::TextButton& b)
{
    b.setColour(juce::TextButton::buttonOnColourId, theme::accent);
    b.setColour(juce::TextButton::textColourOnId, theme::textOnAccent);
    b.setWantsKeyboardFocus(false);
}
} // namespace

/** The row of cards inside the viewport: it holds the controls and paints the cards behind them. */
class RestoreView::Rack : public juce::Component
{
public:
    explicit Rack(RestoreView& ownerToUse) : owner(ownerToUse) {}

    void paint(juce::Graphics& g) override { owner.paintRack(g, g.getClipBounds()); }

private:
    RestoreView& owner;
};

/** One module card's controls. */
struct RestoreView::ModuleControls
{
    explicit ModuleControls(dsp::RestoreModule m) : module(m) {}

    dsp::RestoreModule module;
    ToggleTextButton power{"ON", theme::accent};
    juce::Slider strength{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};
};

RestoreView::RestoreView()
{
    rack = std::make_unique<Rack>(*this);
    viewport.setViewedComponent(rack.get(), false);
    viewport.setScrollBarsShown(false, true);
    viewport.setScrollBarThickness(6);
    addChildComponent(viewport);

    analyseButton.setWantsKeyboardFocus(false);
    analyseButton.setTooltip("Analyse the track's audio for clicks, crackle, hiss, hum, clipping and lossy "
                             "encoding, and guess where it came from. Problems found are marked on its clips.");
    analyseButton.onClick = [this]
    {
        if (onAnalyse && track && !analysing)
            onAnalyse();
    };
    rack->addAndMakeVisible(analyseButton);

    for (const auto m : getRestoreModes())
    {
        auto* chip = modeChips.add(new juce::TextButton(getModeChipName(m)));
        styleToggle(*chip);
        chip->setClickingTogglesState(true);
        chip->setRadioGroupId(modeRadioGroup, juce::dontSendNotification);
        chip->setTooltip(getModeTooltip(m));
        chip->onClick = [this, m, chip]
        {
            if (chip->getToggleState() && m != mode)
                setMode(m);
        };
        rack->addAndMakeVisible(chip);
    }

    for (const auto m : getRestoreModules())
    {
        auto* controls = modules.add(new ModuleControls(m));
        const auto name = dsp::getModuleName(m);
        const auto description = dsp::getModuleDescription(m);
        controls->power.setWantsKeyboardFocus(false);
        controls->power.setTooltip("Turn " + name + " on or off. " + description);
        controls->power.onClick = [this, controls]
        {
            controls->power.setToggleState(!controls->power.getToggleState(), juce::dontSendNotification);
            moduleChanged();
        };
        auto& knob = controls->strength;
        knob.setRange(0.0, 1.0, 0.01);
        knob.setDoubleClickReturnValue(true, 0.5);
        knob.setTooltip(name + " strength: how hard it works (double-click for 50%). " + description);
        knob.setColour(juce::Slider::rotarySliderFillColourId, theme::accent);
        knob.setColour(juce::Slider::rotarySliderOutlineColourId, theme::restoreKnobTrack);
        knob.setColour(juce::Slider::thumbColourId, theme::text);
        knob.onValueChange = [this] { moduleChanged(); };
        rack->addAndMakeVisible(controls->power);
        rack->addAndMakeVisible(knob);
    }

    previewButton.setWantsKeyboardFocus(false);
    previewButton.setTooltip("Render a 10-second loop (the time selection, or around the playhead) restored with "
                             "these settings, to compare with Original / Restored / Difference.");
    previewButton.onClick = [this]
    {
        if (onPreview && track && previewState != PreviewState::rendering)
            onPreview();
    };

    const auto abButton = [this](juce::TextButton& b, engine::RestoreVersion version, const juce::String& tooltip)
    {
        styleToggle(b);
        b.setTooltip(tooltip);
        b.onClick = [this, version]
        {
            if (auditioning == version)
            {
                if (onStopAudition)
                    onStopAudition();
            }
            else if (onAudition)
            {
                onAudition(version);
            }
        };
        rack->addAndMakeVisible(b);
    };
    abButton(originalButton, engine::RestoreVersion::original,
             "Hear the preview as it is now, looping. Click again to stop.");
    abButton(restoredButton, engine::RestoreVersion::restored,
             "Hear the preview restored, looping, level-matched to the original so loudness doesn't sway the "
             "comparison. Click again to stop.");
    abButton(differenceButton, engine::RestoreVersion::difference,
             "Hear only what the restoration removes: you should hear clicks, hiss and hum, not the music. Click "
             "again to stop.");
    originalButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    restoredButton.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    differenceButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    rack->addAndMakeVisible(previewButton);

    styleAccent(restoreButton);
    restoreButton.setWantsKeyboardFocus(false);
    restoreButton.setTooltip("Restore the whole track with these settings. Its clips then play the restored file; "
                             "the original is kept, so you can switch back at any time (and Undo works).");
    restoreButton.onClick = [this]
    {
        if (onRestore && track && !busy)
            onRestore();
    };
    progressBar.setColour(juce::ProgressBar::foregroundColourId, theme::accent);
    progressBar.setColour(juce::ProgressBar::backgroundColourId, theme::control);
    progressBar.setTooltip("How far the restoration has got.");
    cancelButton.setWantsKeyboardFocus(false);
    cancelButton.setTooltip("Stop restoring. The track keeps playing its current audio.");
    cancelButton.onClick = [this]
    {
        if (onCancel)
            onCancel();
    };
    switchButton.setWantsKeyboardFocus(false);
    switchButton.onClick = [this]
    {
        if (onUseRestored && track && track->hasRestored)
            onUseRestored(!track->usingRestored);
    };
    for (auto* c : std::initializer_list<juce::Component*>{&restoreButton, &progressBar, &cancelButton, &switchButton})
        rack->addChildComponent(c);

    settings = dsp::getSettingsForMode(mode, nullptr);
    showSettings();
    updateControls();
}

RestoreView::~RestoreView() = default;

// --- state ------------------------------------------------------------------------------------
void RestoreView::setTrack(std::optional<TrackInfo> t)
{
    if (t == track)
        return;
    const bool newFile = !t || !track || t->file != track->file;
    if (newFile)
    {
        remember();
        report.reset();
        analysing = false;
        previewState = PreviewState::none;
        auditioning.reset();
        status.clear();
        statusIsError = false;
    }
    track = std::move(t);

    if (newFile && track)
    {
        if (const auto it = remembered.find(track->file.getFullPathName()); it != remembered.end())
        {
            mode = it->second.first;
            settings = it->second.second;
        }
        else
        {
            mode = dsp::RestoreMode::automatic;
            settings = dsp::getSettingsForMode(mode, nullptr);
        }
        showSettings();
    }
    viewport.setVisible(track.has_value());
    updateControls();
    repaint();
    rack->repaint();
}

void RestoreView::setAssessment(std::optional<dsp::QualityReport> newReport)
{
    report = std::move(newReport);
    if (mode == dsp::RestoreMode::automatic)
    {
        settings = dsp::getSettingsForMode(mode, report ? &*report : nullptr);
        showSettings();
        remember();
    }
    updateControls();
    rack->repaint();
}

void RestoreView::setAnalysing(bool isNowAnalysing, float newProgress)
{
    analysing = isNowAnalysing;
    analyseProgress = newProgress;
    updateControls();
    rack->repaint(assessmentCard);
}

void RestoreView::setMode(dsp::RestoreMode newMode)
{
    mode = newMode;
    if (mode != dsp::RestoreMode::custom)
        settings = dsp::getSettingsForMode(mode, report ? &*report : nullptr);
    showSettings();
    remember();
    if (onSettingsChanged)
        onSettingsChanged();
    rack->repaint();
}

void RestoreView::moduleChanged()
{
    for (auto* controls : modules)
    {
        auto& module = getModuleSettings(settings, controls->module);
        module.enabled = controls->power.getToggleState();
        module.strength = static_cast<float>(controls->strength.getValue());
    }
    mode = dsp::RestoreMode::custom;
    for (size_t i = 0; i < getRestoreModes().size(); ++i)
        if (getRestoreModes()[i] == mode)
            modeChips[static_cast<int>(i)]->setToggleState(true, juce::dontSendNotification);
    remember();
    if (onSettingsChanged)
        onSettingsChanged();
    rack->repaint();
}

void RestoreView::showSettings()
{
    for (auto* controls : modules)
    {
        const auto& module = getModuleSettings(settings, controls->module);
        controls->power.setToggleState(module.enabled, juce::dontSendNotification);
        controls->strength.setValue(static_cast<double>(module.strength), juce::dontSendNotification);
    }
    for (size_t i = 0; i < getRestoreModes().size(); ++i)
        modeChips[static_cast<int>(i)]->setToggleState(getRestoreModes()[i] == mode, juce::dontSendNotification);
}

void RestoreView::remember()
{
    if (track)
        remembered[track->file.getFullPathName()] = {mode, settings};
}

void RestoreView::setPreview(PreviewState state, double startSeconds, double lengthSeconds, float matchDb)
{
    previewState = state;
    previewStart = startSeconds;
    previewLength = lengthSeconds;
    levelMatchDb = matchDb;
    if (state != PreviewState::ready)
        auditioning.reset();
    updateControls();
    rack->repaint(previewCard);
}

void RestoreView::setAuditioning(std::optional<engine::RestoreVersion> version)
{
    auditioning = version;
    updateControls();
}

void RestoreView::setBusy(bool nowBusy)
{
    if (busy == nowBusy)
        return;
    busy = nowBusy;
    if (busy)
        progress = -1.0;
    updateControls();
    rack->repaint();
}

void RestoreView::setProgress(float p) { progress = p < 0.0f ? -1.0 : juce::jlimit(0.0, 1.0, static_cast<double>(p)); }

void RestoreView::setStatus(const juce::String& s, bool isError)
{
    status = s;
    statusIsError = isError;
    rack->repaint(applyCard);
}

void RestoreView::updateControls()
{
    const bool hasTrack = track.has_value();
    analyseButton.setEnabled(hasTrack && !analysing && !busy);
    analyseButton.setButtonText(report ? "Re-analyse" : "Analyse");
    for (auto* chip : modeChips)
        chip->setEnabled(hasTrack && !busy);
    for (auto* controls : modules)
    {
        controls->power.setEnabled(hasTrack && !busy);
        controls->strength.setEnabled(hasTrack && !busy && controls->power.getToggleState());
    }

    previewButton.setEnabled(hasTrack && previewState != PreviewState::rendering);
    previewButton.setButtonText(previewState == PreviewState::rendering ? "Rendering..."
                                : previewState == PreviewState::ready   ? "Render Again"
                                                                        : "Preview");
    const auto ready = hasTrack && previewState == PreviewState::ready;
    for (auto [button, version] : {std::pair{&originalButton, engine::RestoreVersion::original},
                                   std::pair{&restoredButton, engine::RestoreVersion::restored},
                                   std::pair{&differenceButton, engine::RestoreVersion::difference}})
    {
        button->setEnabled(ready);
        button->setToggleState(ready && auditioning == version, juce::dontSendNotification);
    }

    restoreButton.setVisible(hasTrack && !busy);
    progressBar.setVisible(hasTrack && busy);
    cancelButton.setVisible(hasTrack && busy);
    const auto canSwitch = hasTrack && track->hasRestored && !busy;
    switchButton.setVisible(canSwitch);
    if (canSwitch)
    {
        switchButton.setButtonText(track->usingRestored ? "Switch to Original" : "Use Restored");
        switchButton.setTooltip(track->usingRestored
                                    ? "Play the original audio again. The restored file is kept, so you can switch "
                                      "back."
                                    : "Play the restored audio on every clip of this file.");
    }
    restoreButton.setButtonText(hasTrack && track->hasRestored ? "Restore Again" : "Restore Track");
}

// --- layout -----------------------------------------------------------------------------------
void RestoreView::resized()
{
    viewport.setBounds(getLocalBounds());
    layoutRack();
}

void RestoreView::layoutRack()
{
    constexpr int gap = theme::restoreCardGap;
    constexpr int contentWidth = theme::restoreAssessmentWidth + theme::restoreModeWidth +
                                 5 * theme::restoreModuleWidth + theme::restorePreviewWidth + theme::restoreApplyWidth +
                                 (numCards + 1) * gap;
    const auto needsScroll = contentWidth > viewport.getWidth();
    const auto height = juce::jmax(0, viewport.getHeight() - (needsScroll ? viewport.getScrollBarThickness() : 0));
    rack->setSize(juce::jmax(contentWidth, viewport.getWidth()), height);

    auto row = rack->getLocalBounds().reduced(gap);
    const auto take = [&row](int width)
    {
        auto card = row.removeFromLeft(width);
        row.removeFromLeft(gap);
        return card;
    };
    assessmentCard = take(theme::restoreAssessmentWidth);
    modeCard = take(theme::restoreModeWidth);
    for (auto& card : moduleCards)
        card = take(theme::restoreModuleWidth);
    previewCard = take(theme::restorePreviewWidth);
    applyCard = take(theme::restoreApplyWidth);

    // Assessment: Analyse in the header.
    analyseButton.setBounds(
        assessmentCard.withHeight(theme::restoreCardHeaderHeight).removeFromRight(analyseWidth + 4).reduced(2, 2));

    // Mode chips, two columns.
    {
        const auto body = bodyOf(modeCard);
        const auto chipWidth = (body.getWidth() - theme::restoreChipGap) / modeColumns;
        for (int i = 0; i < modeChips.size(); ++i)
            modeChips[i]->setBounds(body.getX() + (i % modeColumns) * (chipWidth + theme::restoreChipGap),
                                    body.getY() +
                                        (i / modeColumns) * (theme::restoreChipHeight + theme::restoreChipGap),
                                    chipWidth, theme::restoreChipHeight);
    }

    // Modules: power in the header, the knob on top of the body.
    for (int i = 0; i < modules.size(); ++i)
    {
        const auto card = moduleCards[static_cast<size_t>(i)];
        modules[i]->power.setBounds(card.withHeight(theme::restoreCardHeaderHeight)
                                        .removeFromRight(powerWidth + 4)
                                        .reduced(2, 3)
                                        .withTrimmedRight(2));
        const auto body = bodyOf(card);
        modules[i]->strength.setBounds(body.withHeight(theme::restoreKnobSize)
                                           .withSizeKeepingCentre(theme::restoreKnobSize, theme::restoreKnobSize));
    }

    // A/B preview.
    {
        auto body = bodyOf(previewCard);
        previewButton.setBounds(body.removeFromTop(theme::restoreButtonHeight));
        body.removeFromTop(smallGap + 2);
        auto ab = body.removeFromTop(theme::restoreButtonHeight);
        const auto third = ab.getWidth() / 3;
        originalButton.setBounds(ab.removeFromLeft(third));
        restoredButton.setBounds(ab.removeFromLeft(third));
        differenceButton.setBounds(ab);
    }

    // Apply: the action on top, the switch at the bottom.
    {
        auto body = bodyOf(applyCard);
        auto action = body.removeFromTop(actionHeight);
        restoreButton.setBounds(action);
        cancelButton.setBounds(action.removeFromRight(cancelWidth));
        action.removeFromRight(smallGap);
        progressBar.setBounds(action.withSizeKeepingCentre(action.getWidth(), 12));
        switchButton.setBounds(body.removeFromBottom(theme::restoreButtonHeight));
    }
}

// --- painting ---------------------------------------------------------------------------------
void RestoreView::paint(juce::Graphics& g)
{
    g.fillAll(theme::restoreBackground);
    if (!track)
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawFittedText("Select a clip or track to restore its audio: analyse it, then fix clicks, crackle, hiss, "
                         "hum and clipping.",
                         getLocalBounds().reduced(20, 0), juce::Justification::centred, 2);
    }
}

void RestoreView::paintRack(juce::Graphics& g, juce::Rectangle<int> visible) const
{
    g.setColour(theme::restoreBackground);
    g.fillRect(visible);
    if (!track)
        return;

    const auto radius = theme::cornerRadius * 2.0f;
    const auto drawCard = [&](juce::Rectangle<int> card, const juce::String& title, bool on)
    {
        const auto r = card.toFloat();
        g.setColour(on ? theme::restoreCard : theme::restoreCardOff);
        g.fillRoundedRectangle(r, radius);
        auto header = r.withHeight(static_cast<float>(theme::restoreCardHeaderHeight));
        g.setColour(theme::restoreCardHeader);
        g.fillRoundedRectangle(header, radius);
        g.fillRect(header.withTrimmedTop(radius));
        g.setColour(theme::restoreCardOutline);
        g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
        if (title.isNotEmpty())
        {
            g.setColour(on ? theme::textDim : theme::textDim.withAlpha(0.6f));
            g.setFont(theme::font(theme::restoreLabelHeight, true).withExtraKerningFactor(0.08f));
            g.drawText(title.toUpperCase(), headerOf(card), juce::Justification::centredLeft, true);
        }
    };

    // --- assessment: the track, its score ring and findings ---
    drawCard(assessmentCard, {}, true);
    {
        auto header = headerOf(assessmentCard).withTrimmedRight(analyseWidth + 4);
        g.setColour(track->colour);
        g.fillRoundedRectangle(header.removeFromLeft(4).withSizeKeepingCentre(4, 10).toFloat(), 2.0f);
        header.removeFromLeft(6);
        g.setColour(theme::text);
        g.setFont(theme::font(theme::restoreTextHeight, true));
        g.drawText(track->name, header, juce::Justification::centredLeft, true);

        auto body = bodyOf(assessmentCard);
        const auto ringArea = body.removeFromLeft(juce::roundToInt(theme::restoreRingSize) + 10);
        const auto ring = ringArea.toFloat()
                              .withHeight(theme::restoreRingSize)
                              .withSizeKeepingCentre(theme::restoreRingSize, theme::restoreRingSize)
                              .reduced(theme::restoreRingThickness * 0.5f);
        const auto centre = ring.getCentre();
        const auto arcRadius = ring.getWidth() * 0.5f;
        const auto stroke = juce::PathStrokeType(theme::restoreRingThickness, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded);
        juce::Path trackArc;
        trackArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, 0.0f, juce::MathConstants<float>::twoPi,
                               true);
        g.setColour(theme::restoreRingTrack);
        g.strokePath(trackArc, stroke);

        const auto drawArc = [&](float proportion, juce::Colour colour)
        {
            if (proportion <= 0.0f)
                return;
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, 0.0f,
                              juce::MathConstants<float>::twoPi * juce::jmin(1.0f, proportion), true);
            g.setColour(colour);
            g.strokePath(arc, stroke);
        };

        g.setFont(theme::font(theme::restoreScoreHeight, true));
        if (analysing)
        {
            drawArc(analyseProgress < 0.0f ? 0.15f : analyseProgress, theme::accent);
            g.setColour(theme::textDim);
            g.drawText("...", ring, juce::Justification::centred, false);
        }
        else if (report)
        {
            const auto score = juce::jlimit(0.0f, 100.0f, report->overallScore);
            drawArc(score / 100.0f, scoreColour(score));
            g.setColour(theme::text);
            g.drawText(juce::String(juce::roundToInt(score)), ring, juce::Justification::centred, false);
        }
        else
        {
            g.setColour(theme::textDim);
            g.drawText("-", ring, juce::Justification::centred, false);
        }

        // Right of the ring: the source guess, then the findings.
        body.removeFromLeft(smallGap);
        if (analysing)
        {
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::restoreTextHeight));
            const auto percent =
                analyseProgress >= 0.0f ? " " + juce::String(juce::roundToInt(analyseProgress * 100.0f)) + "%" : "";
            g.drawText("Analysing" + juce::String(percent) + "...", body.removeFromTop(theme::restoreFindingHeight + 2),
                       juce::Justification::centredLeft, true);
        }
        else if (!report)
        {
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::restoreSmallHeight + 0.5f));
            g.drawFittedText("Not analysed yet. Analyse checks for clicks, crackle, hiss, hum and clipping, and "
                             "marks the problems on the clips.",
                             body, juce::Justification::topLeft, 5, 1.0f);
        }
        else
        {
            const auto guess = report->sourceGuess.isNotEmpty() ? report->sourceGuess : juce::String("Unknown source");
            g.setColour(theme::text);
            g.setFont(theme::font(theme::restoreTextHeight, true));
            g.drawText(guess + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + getScoreWord(report->overallScore),
                       body.removeFromTop(theme::restoreFindingHeight + 3), juce::Justification::centredLeft, true);

            g.setFont(theme::font(theme::restoreSmallHeight + 0.5f));
            const auto& findings = report->findings;
            if (findings.empty())
            {
                g.setColour(theme::textDim);
                g.drawText("No problems found.", body.removeFromTop(theme::restoreFindingHeight),
                           juce::Justification::centredLeft, true);
            }
            const auto rows = juce::jmax(1, body.getHeight() / theme::restoreFindingHeight);
            const auto total = static_cast<int>(findings.size());
            const auto shown = total > rows ? rows - 1 : total;
            for (int i = 0; i < shown; ++i)
            {
                const auto& finding = findings[static_cast<size_t>(i)];
                auto line = body.removeFromTop(theme::restoreFindingHeight);
                const auto dot = line.removeFromLeft(10).toFloat().withSizeKeepingCentre(theme::restoreSeverityDotSize,
                                                                                         theme::restoreSeverityDotSize);
                g.setColour(severityColour(getFindingSeverity(finding, *report)));
                g.fillEllipse(dot);
                g.setColour(theme::text);
                g.drawText(finding, line, juce::Justification::centredLeft, true);
            }
            if (shown < total)
            {
                g.setColour(theme::textDim);
                g.drawText("+" + juce::String(total - shown) + " more", body.removeFromTop(theme::restoreFindingHeight),
                           juce::Justification::centredLeft, true);
            }
        }
    }

    // --- mode ---
    drawCard(modeCard, "Mode", true);

    // --- modules ---
    for (int i = 0; i < modules.size(); ++i)
    {
        const auto& controls = *modules[i];
        const auto card = moduleCards[static_cast<size_t>(i)];
        const auto& module = getModuleSettings(settings, controls.module);
        drawCard(card, getModuleTitle(controls.module), module.enabled);

        auto body = bodyOf(card);
        body.removeFromTop(theme::restoreKnobSize);
        g.setColour(module.enabled ? theme::text : theme::textDim);
        g.setFont(theme::font(theme::restoreSmallHeight));
        g.drawText(module.enabled ? juce::String(juce::roundToInt(module.strength * 100.0f)) + "%"
                                  : juce::String("Off"),
                   body.removeFromTop(percentHeight), juce::Justification::centred, false);

        const auto badgeArea = body.removeFromBottom(theme::restoreBadgeHeight);
        if (report)
        {
            const auto badge = getModuleBadge(controls.module, *report);
            g.setFont(theme::font(theme::restoreSmallHeight));
            if (badge.isEmpty())
            {
                g.setColour(theme::textDim.withAlpha(0.7f));
                g.drawText("none found", badgeArea, juce::Justification::centred, false);
            }
            else
            {
                const auto width =
                    juce::jmin(static_cast<float>(badgeArea.getWidth()),
                               juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), badge) + 12.0f);
                const auto pill =
                    badgeArea.toFloat().withSizeKeepingCentre(width, static_cast<float>(badgeArea.getHeight()));
                g.setColour(theme::restoreBadge);
                g.fillRoundedRectangle(pill, pill.getHeight() * 0.5f);
                g.setColour(theme::restoreBadgeText);
                g.drawText(badge, pill, juce::Justification::centred, false);
            }
        }
    }

    // --- A/B preview ---
    drawCard(previewCard, "A/B Preview", true);
    {
        auto body = bodyOf(previewCard);
        body.removeFromTop(2 * theme::restoreButtonHeight + smallGap + 2 + smallGap);
        g.setFont(theme::font(theme::restoreSmallHeight + 0.5f));
        g.setColour(theme::textDim);
        juce::String text;
        if (previewState == PreviewState::rendering)
            text = "Rendering the preview...";
        else if (previewState == PreviewState::ready)
            text = formatTime(previewStart) + juce::String(juce::CharPointer_UTF8(" \xe2\x80\x93 ")) +
                   formatTime(previewStart + previewLength) + ", looping. Level-matched " +
                   (levelMatchDb >= 0.0f ? "+" : "") + juce::String(levelMatchDb, 1) + " dB.";
        else
            text = "10 s of the time selection, or around the playhead.";
        g.drawFittedText(text, body, juce::Justification::topLeft, 3, 1.0f);
    }

    // --- apply ---
    drawCard(applyCard, "Restore", true);
    {
        auto body = bodyOf(applyCard);
        body.removeFromTop(actionHeight + smallGap);
        body.removeFromBottom(theme::restoreButtonHeight + 2);
        const auto stateLine = body.removeFromBottom(theme::restoreFindingHeight);
        g.setFont(theme::font(theme::restoreSmallHeight + 0.5f));
        if (status.isNotEmpty())
        {
            g.setColour(statusIsError ? theme::restoreScorePoor : theme::textDim);
            g.drawFittedText(status, body, juce::Justification::topLeft, 2, 1.0f);
        }
        if (track->hasRestored)
        {
            g.setColour(track->usingRestored ? theme::restoreScoreGood : theme::textDim);
            g.drawText(track->usingRestored ? "Using Restored" : "Using Original", stateLine,
                       juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour(theme::textDim);
            g.drawText("Offline: renders a restored copy", stateLine, juce::Justification::centredLeft, true);
        }
    }
}

} // namespace gedit::ui
