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

#include "UI/Stems/StemsSetupWizard.h"

#include "UI/Stems/ModelText.h"
#include "UI/Theme.h"
#include "UI/Widgets/ProgressRing.h"

#include <algorithm>
#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr int titleHeight = 34;
constexpr int subtitleHeight = 42; // two lines
constexpr int chipHeight = 24;
constexpr int noteHeight = 18;
constexpr int overviewHeight = 136;
constexpr std::array<const char*, 4> stepNames{"Welcome", "Quality", "Download", "Done"};

struct StemLane
{
    const char* name;
    juce::Colour colour;
};

const std::array<StemLane, 4>& getLanes()
{
    static const std::array<StemLane, 4> lanes{{{"Vocals", theme::stemVocals},
                                                {"Drums", theme::stemDrums},
                                                {"Bass", theme::stemBass},
                                                {"Other", theme::stemOther}}};
    return lanes;
}

/** Deterministic "noise" in 0..1. */
float hashNoise(float u) { return 0.5f + 0.5f * std::sin(u * 917.3f + std::sin(u * 211.7f) * 3.0f); }

/** Each stem's loudness 0..1 at position `u` (0..1 across the illustration), shaped so the lanes
    read as what they are: phrased vocals, punchy drums, a smooth bass line and busy "other". */
float stemLevel(size_t stem, float u)
{
    const auto pi = juce::MathConstants<float>::pi;
    switch (stem)
    {
        case 0: // vocals: phrases with gaps
        {
            const auto phrase = juce::jmax(0.0f, std::sin(u * 2.0f * pi * 3.2f + 0.6f));
            return juce::jlimit(0.05f, 1.0f, phrase * (0.55f + 0.45f * hashNoise(u * 3.0f)));
        }
        case 1: // drums: a kick every beat, hats between
        {
            const auto beat = u * 26.0f;
            const auto phase = beat - std::floor(beat);
            return juce::jlimit(0.08f, 1.0f, std::exp(-phase * 7.0f) + 0.18f * hashNoise(u * 7.0f));
        }
        case 2: // bass: slow and round
            return 0.45f + 0.3f * std::sin(u * 2.0f * pi * 5.0f) * std::sin(u * 2.0f * pi * 1.3f + 0.4f) +
                   0.1f * hashNoise(u);
        default: // other: busy, mid-level
            return 0.35f + 0.25f * std::abs(std::sin(u * 2.0f * pi * 11.0f + 1.0f)) + 0.25f * hashNoise(u * 5.0f);
    }
}

float smoothStep(float t)
{
    t = juce::jlimit(0.0f, 1.0f, t);
    return t * t * (3.0f - 2.0f * t);
}

juce::TextButton& stylePrimary(juce::TextButton& button)
{
    button.setColour(juce::TextButton::buttonColourId, theme::accent);
    button.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);
    return button;
}

juce::TextButton& styleSecondary(juce::TextButton& button)
{
    button.setColour(juce::TextButton::buttonColourId, theme::control);
    button.setColour(juce::TextButton::textColourOffId, theme::text);
    return button;
}

float textWidth(const juce::Font& font, const juce::String& text)
{
    return juce::GlyphArrangement::getStringWidth(font, text);
}
} // namespace

// --- quality card ---------------------------------------------------------------------------------
/** One choice on the Quality step: a selectable card with a radio mark, a description and the
    download size. */
class StemsSetupWizard::QualityCard : public juce::Button
{
public:
    QualityCard(ai::StemQuality q, juce::String cardDescription, juce::String speedText, bool isRecommended)
        : juce::Button(getQualityName(q)),
          quality(q),
          description(std::move(cardDescription)),
          speed(std::move(speedText)),
          recommended(isRecommended)
    {
        setClickingTogglesState(false);
        setWantsKeyboardFocus(false);
    }

    const ai::StemQuality quality;

    void setDownload(juce::int64 bytes, int modelCount)
    {
        sizeText = bytes > 0 ? formatByteSize(bytes) : juce::String("-");
        modelsText = juce::String(modelCount);
        setTooltip("Separate with " + getQualityName(quality) + " quality: downloads " +
                   (bytes > 0 ? formatByteSize(bytes) : juce::String("its models")) + " once");
        repaint();
    }

    void paintButton(juce::Graphics& g, bool isHighlighted, bool) override
    {
        const auto selected = getToggleState();
        auto area = getLocalBounds().toFloat().reduced(1.0f);

        g.setColour(isHighlighted && !selected ? theme::cardHover : theme::card);
        g.fillRoundedRectangle(area, theme::cardRadius);
        if (selected)
        {
            g.setColour(theme::accent.withAlpha(0.07f));
            g.fillRoundedRectangle(area, theme::cardRadius);
        }
        g.setColour(selected ? theme::accent : theme::cardOutline);
        g.drawRoundedRectangle(area, theme::cardRadius, selected ? 1.6f : 1.0f);

        auto content = area.reduced(20.0f, 18.0f);

        // Radio mark, name and the "Recommended" pill.
        auto top = content.removeFromTop(22.0f);
        const auto radio = top.removeFromLeft(18.0f).withSizeKeepingCentre(16.0f, 16.0f);
        g.setColour(selected ? theme::accent : theme::textDim);
        g.drawEllipse(radio.reduced(0.75f), 1.5f);
        if (selected)
            g.fillEllipse(radio.reduced(4.0f));
        top.removeFromLeft(10.0f);

        const auto nameFont = theme::font(17.0f, true);
        g.setColour(theme::text);
        g.setFont(nameFont);
        g.drawText(getButtonText(), top, juce::Justification::centredLeft, false);

        if (recommended)
        {
            const auto pillFont = theme::font(theme::wizardLabelHeight, true).withExtraKerningFactor(0.1f);
            const juce::String pillText("RECOMMENDED");
            const auto pillWidth = textWidth(pillFont, pillText) + 16.0f;
            const auto pill = top.removeFromRight(pillWidth).withSizeKeepingCentre(pillWidth, 18.0f);
            g.setColour(theme::accent.withAlpha(0.16f));
            g.fillRoundedRectangle(pill, pill.getHeight() * 0.5f);
            g.setColour(theme::accent);
            g.setFont(pillFont);
            g.drawText(pillText, pill, juce::Justification::centred, false);
        }

        content.removeFromTop(12.0f);
        g.setColour(theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawFittedText(description, content.removeFromTop(56.0f).toNearestInt(), juce::Justification::topLeft, 3,
                         1.0f);

        // Divider, then the numbers.
        auto stats = content.removeFromBottom(46.0f);
        g.setColour(theme::cardDivider);
        g.fillRect(stats.removeFromTop(1.0f));
        stats.removeFromTop(10.0f);

        const std::array<std::pair<const char*, juce::String>, 3> columns{
            {{"DOWNLOAD", sizeText}, {"MODELS", modelsText}, {"SPEED", speed}}};
        const auto columnWidth = stats.getWidth() / static_cast<float>(columns.size());
        for (const auto& [label, value] : columns)
        {
            auto stat = stats.removeFromLeft(columnWidth);
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::wizardLabelHeight, true).withExtraKerningFactor(0.08f));
            g.drawText(label, stat.removeFromTop(14.0f), juce::Justification::centredLeft, false);
            g.setColour(theme::text);
            g.setFont(theme::font(15.0f, true));
            g.drawText(value, stat, juce::Justification::centredLeft, true);
        }
    }

private:
    juce::String description, speed, sizeText{"-"}, modelsText{"-"};
    bool recommended;
};

// --- wizard ---------------------------------------------------------------------------------------
StemsSetupWizard::StemsSetupWizard()
{
    ultraCard = std::make_unique<QualityCard>(
        ai::StemQuality::ultra, getQualityDescription(ai::StemQuality::ultra) + ". The only one with guitar and piano.",
        "Thorough", true);
    balancedCard = std::make_unique<QualityCard>(
        ai::StemQuality::balanced, getQualityDescription(ai::StemQuality::balanced) + " than Fast, in one model.",
        "Medium", false);
    fastCard = std::make_unique<QualityCard>(ai::StemQuality::fast,
                                             getQualityDescription(ai::StemQuality::fast) + ". The smallest download.",
                                             "Quickest", false);

    for (auto* card : getCards())
    {
        card->onClick = [this, card] { setSelectedQuality(card->quality); };
        addChildComponent(*card);
    }

    for (auto* button : {&primaryButton, &secondaryButton})
    {
        button->setWantsKeyboardFocus(false); // Space must keep reaching the app's play command
        addChildComponent(*button);
    }

    primaryButton.onClick = [this]
    {
        switch (step)
        {
            case Step::welcome: showStep(Step::quality); break;
            case Step::quality: startInstall(); break;
            case Step::download:
                if (downloadState == DownloadState::paused || downloadState == DownloadState::failed)
                    startInstall();
                break;
            case Step::done:
                if (onFinished)
                    onFinished();
                break;
        }
    };
    secondaryButton.onClick = [this]
    {
        switch (step)
        {
            case Step::welcome:
                if (onDismissed)
                    onDismissed();
                break;
            case Step::quality: showStep(Step::welcome); break;
            case Step::download:
                if (downloadState == DownloadState::running)
                {
                    downloadState = DownloadState::cancelling;
                    updateControls();
                    repaint();
                    if (onCancel)
                        onCancel();
                }
                else if (downloadState != DownloadState::cancelling)
                    showStep(Step::quality);
                break;
            case Step::done: break;
        }
    };

    setSelectedQuality(ai::StemQuality::ultra);
    updateControls();
}

StemsSetupWizard::~StemsSetupWizard() = default;

std::array<StemsSetupWizard::QualityCard*, 3> StemsSetupWizard::getCards() const
{
    // In getStemQualities() order, so getStemQualityIndex() finds a quality's card.
    return {fastCard.get(), balancedCard.get(), ultraCard.get()};
}

const std::vector<ai::ModelInfo>& StemsSetupWizard::getModels(ai::StemQuality quality) const
{
    return models[ai::getStemQualityIndex(quality)];
}

void StemsSetupWizard::setModels(ai::StemQuality quality, std::vector<ai::ModelInfo> newModels)
{
    models[ai::getStemQualityIndex(quality)] = std::move(newModels);
    const auto& list = getModels(quality);
    getCards()[ai::getStemQualityIndex(quality)]->setDownload(getTotalSize(list), static_cast<int>(list.size()));
    if (quality == selectedQuality)
        progress.assign(list.size(), 0.0f);
    updateControls();
    resized();
    repaint();
}

void StemsSetupWizard::setSelectedQuality(ai::StemQuality quality)
{
    selectedQuality = quality;
    for (auto* card : getCards())
        card->setToggleState(card->quality == quality, juce::dontSendNotification);
    progress.assign(getModels(quality).size(), 0.0f);
    updateControls();
    resized();
    repaint();
}

void StemsSetupWizard::setDownloadProgress(int modelIndex, float modelProgress)
{
    if (modelIndex < 0 || static_cast<size_t>(modelIndex) >= progress.size())
        return;
    progress[static_cast<size_t>(modelIndex)] = juce::jlimit(0.0f, 1.0f, modelProgress);
    // Models before the one downloading are finished (skipped ones report no progress of their own).
    for (int i = 0; i < modelIndex; ++i)
        progress[static_cast<size_t>(i)] = 1.0f;
    repaint();
}

void StemsSetupWizard::setInstallResult(const juce::Result& result)
{
    if (result.wasOk())
    {
        std::fill(progress.begin(), progress.end(), 1.0f);
        showStep(Step::done);
        return;
    }

    // "Cancelled." is core::Job::cancelledResult(); the ui layer can use it, but compares the text so
    // a cancel requested here always reads as a pause.
    const auto cancelled = downloadState == DownloadState::cancelling || result.getErrorMessage() == "Cancelled.";
    downloadState = cancelled ? DownloadState::paused : DownloadState::failed;
    errorMessage = cancelled ? juce::String() : result.getErrorMessage();
    if (step != Step::download)
        showStep(Step::download);
    updateControls();
    repaint();
}

void StemsSetupWizard::showStep(Step newStep)
{
    step = newStep;
    updateControls();
    resized();
    repaint();
}

void StemsSetupWizard::startInstall()
{
    downloadState = DownloadState::running;
    errorMessage.clear();
    if (progress.size() != getModels(selectedQuality).size())
        progress.assign(getModels(selectedQuality).size(), 0.0f);
    showStep(Step::download);
    if (onInstallRequested)
        onInstallRequested(selectedQuality);
}

float StemsSetupWizard::getOverallProgress() const
{
    const auto& list = getModels(selectedQuality);
    double total = 0.0, done = 0.0;
    for (size_t i = 0; i < list.size() && i < progress.size(); ++i)
    {
        const auto weight = list[i].sizeBytes > 0 ? static_cast<double>(list[i].sizeBytes) : 1.0;
        total += weight;
        done += weight * static_cast<double>(progress[i]);
    }
    return total > 0.0 ? static_cast<float>(done / total) : 0.0f;
}

void StemsSetupWizard::updateControls()
{
    const auto size = formatByteSize(getTotalSize(getModels(selectedQuality)));
    const auto qualityName = getQualityName(selectedQuality);

    for (auto* card : getCards())
        card->setVisible(step == Step::quality);

    auto set = [](juce::TextButton& button, bool visible, const juce::String& text, const juce::String& tooltip)
    {
        button.setVisible(visible);
        button.setButtonText(text);
        button.setTooltip(tooltip);
        button.setEnabled(true);
    };

    switch (step)
    {
        case Step::welcome:
            set(stylePrimary(primaryButton), true, "Get started", "Choose a quality and download the models");
            set(styleSecondary(secondaryButton), true, "Not now", "Close the setup; you can come back to it any time");
            break;
        case Step::quality:
            set(stylePrimary(primaryButton), true, "Download " + size,
                "Download the " + qualityName + " models (" + size + ") to this Mac");
            set(styleSecondary(secondaryButton), true, "Back", "Back to the introduction");
            primaryButton.setEnabled(!getModels(selectedQuality).empty());
            break;
        case Step::download:
            switch (downloadState)
            {
                case DownloadState::running:
                case DownloadState::cancelling:
                    set(stylePrimary(primaryButton), false, {}, {});
                    set(styleSecondary(secondaryButton), true,
                        downloadState == DownloadState::cancelling ? "Cancelling..." : "Cancel",
                        "Stop the download. What's downloaded so far is kept, so you can resume later");
                    secondaryButton.setEnabled(downloadState == DownloadState::running);
                    break;
                case DownloadState::paused:
                    set(stylePrimary(primaryButton), true, "Resume download",
                        "Carry on downloading from where it stopped");
                    set(styleSecondary(secondaryButton), true, "Back", "Back to the quality choice");
                    break;
                case DownloadState::failed:
                    set(stylePrimary(primaryButton), true, "Try again", "Download again, resuming any partial files");
                    set(styleSecondary(secondaryButton), true, "Back", "Back to the quality choice");
                    break;
            }
            break;
        case Step::done:
            set(stylePrimary(primaryButton), true, "Separate your first track",
                "Close the setup and separate a track into stems");
            set(styleSecondary(secondaryButton), false, {}, {});
            break;
    }
}

// --- layout ---------------------------------------------------------------------------------------
void StemsSetupWizard::resized()
{
    const auto bounds = getLocalBounds();
    const auto width = juce::jmin(theme::wizardMaxWidth, bounds.getWidth() - 2 * theme::wizardPadding);
    stepperArea = bounds.withTrimmedTop(theme::wizardPadding)
                      .removeFromTop(theme::wizardStepperHeight)
                      .withSizeKeepingCentre(width, theme::wizardStepperHeight);

    // The step's block is centred in the space under the step indicator (a little above the middle).
    const auto space = bounds.withTrimmedTop(stepperArea.getBottom() + 16).withTrimmedBottom(theme::wizardPadding);
    const auto numModels = static_cast<int>(getModels(selectedQuality).size());
    int blockHeight = 0;
    switch (step)
    {
        case Step::welcome:
            blockHeight = theme::wizardIllustrationHeight + 24 + titleHeight + 6 + subtitleHeight + 16 + chipHeight +
                          30 + theme::wizardButtonHeight + 14 + noteHeight;
            break;
        case Step::quality:
            blockHeight = titleHeight + 6 + subtitleHeight + 20 + theme::wizardCardHeight + 16 + noteHeight + 24 +
                          theme::wizardButtonHeight;
            break;
        case Step::download:
            blockHeight = titleHeight + 6 + subtitleHeight + 20 + overviewHeight + 12 +
                          numModels * theme::wizardModelRowHeight + 24 + theme::wizardButtonHeight;
            break;
        case Step::done:
            blockHeight = static_cast<int>(theme::progressRingSize) + 26 + titleHeight + 6 + subtitleHeight + 30 +
                          theme::wizardButtonHeight;
            break;
    }
    const auto top = space.getY() + juce::jmax(0, (space.getHeight() - blockHeight) * 9 / 20);
    column = juce::Rectangle<int>(bounds.getCentreX() - width / 2, top, width, blockHeight);
    auto block = column;

    illustrationArea = titleArea = subtitleArea = chipsArea = noteArea = overviewArea = listArea = heroArea = {};
    juce::Rectangle<int> buttonsArea;

    switch (step)
    {
        case Step::welcome:
            illustrationArea = block.removeFromTop(theme::wizardIllustrationHeight);
            block.removeFromTop(24);
            titleArea = block.removeFromTop(titleHeight);
            block.removeFromTop(6);
            subtitleArea = block.removeFromTop(subtitleHeight);
            block.removeFromTop(16);
            chipsArea = block.removeFromTop(chipHeight);
            block.removeFromTop(30);
            buttonsArea = block.removeFromTop(theme::wizardButtonHeight);
            block.removeFromTop(14);
            noteArea = block.removeFromTop(noteHeight);
            break;
        case Step::quality:
        {
            titleArea = block.removeFromTop(titleHeight);
            block.removeFromTop(6);
            subtitleArea = block.removeFromTop(subtitleHeight);
            block.removeFromTop(20);
            // Three cards need more room than the column: they spread wider, still centred.
            auto cards = block.removeFromTop(theme::wizardCardHeight)
                             .withSizeKeepingCentre(
                                 juce::jmin(theme::wizardCardsMaxWidth, bounds.getWidth() - 2 * theme::wizardPadding),
                                 theme::wizardCardHeight);
            const auto cardWidth = (cards.getWidth() - 2 * theme::wizardCardGap) / 3;
            fastCard->setBounds(cards.removeFromLeft(cardWidth));
            ultraCard->setBounds(cards.removeFromRight(cardWidth));
            balancedCard->setBounds(cards.withSizeKeepingCentre(cardWidth, cards.getHeight()));
            block.removeFromTop(16);
            noteArea = block.removeFromTop(noteHeight);
            block.removeFromTop(24);
            buttonsArea = block.removeFromTop(theme::wizardButtonHeight);
            break;
        }
        case Step::download:
            titleArea = block.removeFromTop(titleHeight);
            block.removeFromTop(6);
            subtitleArea = block.removeFromTop(subtitleHeight);
            block.removeFromTop(20);
            overviewArea = block.removeFromTop(overviewHeight);
            block.removeFromTop(12);
            listArea = block.removeFromTop(numModels * theme::wizardModelRowHeight);
            block.removeFromTop(24);
            buttonsArea = block.removeFromTop(theme::wizardButtonHeight);
            break;
        case Step::done:
            heroArea = block.removeFromTop(static_cast<int>(theme::progressRingSize));
            block.removeFromTop(26);
            titleArea = block.removeFromTop(titleHeight);
            block.removeFromTop(6);
            subtitleArea = block.removeFromTop(subtitleHeight);
            block.removeFromTop(30);
            buttonsArea = block.removeFromTop(theme::wizardButtonHeight);
            break;
    }

    // Buttons: centred, the secondary one to the left of the primary one.
    const auto showPrimary = primaryButton.isVisible(), showSecondary = secondaryButton.isVisible();
    const auto primaryWidth =
        juce::jmax(theme::wizardPrimaryButtonWidth,
                   juce::roundToInt(textWidth(theme::font(14.0f), primaryButton.getButtonText())) + 40);
    const auto total = (showPrimary ? primaryWidth : 0) + (showSecondary ? theme::wizardButtonWidth : 0) +
                       (showPrimary && showSecondary ? theme::wizardButtonGap : 0);
    auto row = buttonsArea.withSizeKeepingCentre(total, theme::wizardButtonHeight);
    if (showSecondary)
    {
        secondaryButton.setBounds(row.removeFromLeft(theme::wizardButtonWidth));
        row.removeFromLeft(theme::wizardButtonGap);
    }
    if (showPrimary)
        primaryButton.setBounds(row.removeFromLeft(primaryWidth));

    buildIllustration();
}

void StemsSetupWizard::buildIllustration()
{
    illustration.clear();
    if (illustrationArea.isEmpty())
        return;

    // The mix on the left flows right and fans out into four coloured lanes, one per stem.
    const auto area = illustrationArea.toFloat();
    const auto centreY = area.getCentreY();
    const auto laneGap = area.getHeight() / 4.0f;
    const auto splitStart = 0.36f, splitEnd = 0.6f;
    const auto mixHalfHeight = area.getHeight() * 0.34f;
    const auto laneHalfHeight = laneGap * 0.36f;
    constexpr float barStep = 4.0f, barWidth = 2.0f;
    const auto& lanes = getLanes();

    for (auto x = area.getX(); x < area.getRight(); x += barStep)
    {
        const auto u = (x - area.getX()) / area.getWidth();
        const auto edgeFade = smoothStep(u / 0.08f) * smoothStep((1.0f - u) / 0.08f);
        const auto t = smoothStep((u - splitStart) / (splitEnd - splitStart));

        float mix = 0.0f;
        for (size_t s = 0; s < lanes.size(); ++s)
            mix += stemLevel(s, u);
        mix = juce::jlimit(0.12f, 1.0f, mix / 2.6f);

        if (t <= 0.0f)
        {
            const auto half = juce::jmax(1.0f, mixHalfHeight * mix * edgeFade);
            illustration.push_back({{x, centreY - half, barWidth, half * 2.0f},
                                    theme::illustrationMix.withAlpha(0.25f + 0.65f * edgeFade)});
            continue;
        }

        for (size_t s = 0; s < lanes.size(); ++s)
        {
            const auto laneY = area.getY() + laneGap * (static_cast<float>(s) + 0.5f);
            const auto y = juce::jmap(t, centreY, laneY);
            const auto level = juce::jmap(t, mix * 0.5f, stemLevel(s, u));
            const auto maxHalf = juce::jmap(t, mixHalfHeight * 0.5f, laneHalfHeight);
            const auto half = juce::jmax(1.0f, maxHalf * level * edgeFade);
            const auto colour = theme::illustrationMix.interpolatedWith(lanes[s].colour, t);
            illustration.push_back({{x, y - half, barWidth, half * 2.0f},
                                    colour.withAlpha((0.45f + 0.5f * t) * (0.3f + 0.7f * edgeFade))});
        }
    }
}

// --- painting -------------------------------------------------------------------------------------
void StemsSetupWizard::paint(juce::Graphics& g)
{
    g.fillAll(theme::wizardBackground);
    paintStepper(g);
    switch (step)
    {
        case Step::welcome: paintWelcome(g); break;
        case Step::quality: paintQuality(g); break;
        case Step::download: paintDownload(g); break;
        case Step::done: paintDone(g); break;
    }
}

void StemsSetupWizard::paintStepper(juce::Graphics& g) const
{
    const auto labelFont = theme::font(12.0f);
    constexpr float dot = 18.0f, labelGap = 8.0f, connector = 34.0f, connectorGap = 10.0f;

    float total = 0.0f;
    for (size_t i = 0; i < stepNames.size(); ++i)
        total += dot + labelGap + textWidth(labelFont, stepNames[i]) +
                 (i + 1 < stepNames.size() ? 2.0f * connectorGap + connector : 0.0f);

    const auto area = stepperArea.toFloat();
    auto x = area.getCentreX() - total * 0.5f;
    const auto cy = area.getCentreY();
    const auto current = static_cast<size_t>(step);

    for (size_t i = 0; i < stepNames.size(); ++i)
    {
        const auto circle = juce::Rectangle<float>(x, cy - dot * 0.5f, dot, dot);
        if (i < current)
        {
            g.setColour(theme::accent.withAlpha(0.18f));
            g.fillEllipse(circle);
            drawTick(g, circle.reduced(5.5f, 6.0f), 1.8f, theme::accent);
        }
        else if (i == current)
        {
            g.setColour(theme::accent);
            g.fillEllipse(circle);
            g.setColour(theme::textOnAccent);
            g.setFont(theme::font(11.0f, true));
            g.drawText(juce::String(static_cast<int>(i) + 1), circle, juce::Justification::centred, false);
        }
        else
        {
            g.setColour(theme::stepTodo);
            g.drawEllipse(circle.reduced(0.75f), 1.5f);
            g.setColour(theme::textDim);
            g.setFont(theme::font(11.0f, true));
            g.drawText(juce::String(static_cast<int>(i) + 1), circle, juce::Justification::centred, false);
        }
        x += dot + labelGap;

        const auto labelWidth = textWidth(labelFont, stepNames[i]);
        g.setColour(i == current ? theme::text : theme::textDim);
        g.setFont(i == current ? theme::font(12.0f, true) : labelFont);
        g.drawText(stepNames[i], juce::Rectangle<float>(x, area.getY(), labelWidth + 4.0f, area.getHeight()),
                   juce::Justification::centredLeft, false);
        x += labelWidth;

        if (i + 1 < stepNames.size())
        {
            x += connectorGap;
            g.setColour(i < current ? theme::accent.withAlpha(0.5f) : theme::stepTodo);
            g.fillRect(juce::Rectangle<float>(x, cy - 0.5f, connector, 1.0f));
            x += connector + connectorGap;
        }
    }
}

void StemsSetupWizard::paintTitle(juce::Graphics& g, const juce::String& title, const juce::String& subtitle,
                                  juce::Colour subtitleColour) const
{
    g.setColour(theme::text);
    g.setFont(theme::font(theme::wizardTitleHeight, true));
    g.drawText(title, titleArea, juce::Justification::centred, true);

    g.setColour(subtitleColour);
    g.setFont(theme::font(theme::wizardTextHeight));
    g.drawFittedText(subtitle, subtitleArea.reduced(20, 0), juce::Justification::centredTop, 2, 1.0f);
}

void StemsSetupWizard::paintWelcome(juce::Graphics& g) const
{
    // A soft glow where the mix splits, then the waveform.
    const auto area = illustrationArea.toFloat();
    const auto glowCentre = area.getRelativePoint(0.48f, 0.5f);
    juce::ColourGradient glow(theme::wizardGlow, glowCentre, theme::wizardGlow.withAlpha(0.0f),
                              glowCentre.translated(area.getWidth() * 0.42f, 0.0f), true);
    g.setGradientFill(glow);
    g.fillEllipse(area.withSizeKeepingCentre(area.getWidth() * 0.84f, area.getHeight() * 1.3f).withCentre(glowCentre));

    for (const auto& bar : illustration)
    {
        g.setColour(bar.colour);
        g.fillRoundedRectangle(bar.area, 1.0f);
    }

    paintTitle(g, "Split any track into stems",
               "Pull the vocals, drums, bass and everything else out of a mix, so you can mute, solo and "
               "rearrange them in your edit.",
               theme::textDim);

    // Stem chips.
    const auto chipFont = theme::font(12.0f, true);
    const auto& lanes = getLanes();
    constexpr float chipGap = 8.0f, dotSize = 7.0f;
    float total = 0.0f;
    for (const auto& lane : lanes)
        total += textWidth(chipFont, lane.name) + 34.0f + chipGap;
    total -= chipGap;
    auto x = chipsArea.toFloat().getCentreX() - total * 0.5f;
    for (const auto& lane : lanes)
    {
        const auto width = textWidth(chipFont, lane.name) + 34.0f;
        const auto chip = juce::Rectangle<float>(x, static_cast<float>(chipsArea.getY()), width,
                                                 static_cast<float>(chipsArea.getHeight()));
        g.setColour(lane.colour.withAlpha(0.12f));
        g.fillRoundedRectangle(chip, chip.getHeight() * 0.5f);
        g.setColour(lane.colour);
        g.fillEllipse(
            juce::Rectangle<float>(chip.getX() + 11.0f, chip.getCentreY() - dotSize * 0.5f, dotSize, dotSize));
        g.setFont(chipFont);
        g.drawText(lane.name, chip.withTrimmedLeft(24.0f), juce::Justification::centredLeft, false);
        x += width + chipGap;
    }

    const auto& ultra = getModels(ai::StemQuality::ultra);
    const auto size = getTotalSize(ultra);
    g.setColour(theme::textDim.withAlpha(0.8f));
    g.setFont(theme::font(theme::wizardSmallHeight));
    g.drawText((size > 0 ? "A one-time download of up to " + formatByteSize(size) + ". "
                         : juce::String("A one-time download. ")) +
                   "Separation runs on this Mac; nothing is uploaded.",
               noteArea, juce::Justification::centred, true);
}

void StemsSetupWizard::paintQuality(juce::Graphics& g) const
{
    paintTitle(g, "Choose your quality",
               "All three give you vocals, drums, bass and other; Ultra adds guitar and piano. You can switch, "
               "or add another, later in Settings.",
               theme::textDim);

    g.setColour(theme::textDim.withAlpha(0.8f));
    g.setFont(theme::font(theme::wizardSmallHeight));
    g.drawText("Models are kept in Application Support. Remove them any time in Settings > Models.", noteArea,
               juce::Justification::centred, true);
}

void StemsSetupWizard::paintDownload(juce::Graphics& g) const
{
    const auto& list = getModels(selectedQuality);
    const auto qualityName = getQualityName(selectedQuality);
    const auto overall = getOverallProgress();

    switch (downloadState)
    {
        case DownloadState::running:
            paintTitle(g, "Downloading " + qualityName + " models",
                       "Keep working while this runs. If it's interrupted, it picks up where it left off.",
                       theme::textDim);
            break;
        case DownloadState::cancelling:
            paintTitle(g, "Stopping the download", "Keeping what's downloaded so far...", theme::textDim);
            break;
        case DownloadState::paused:
            paintTitle(g, "Download paused", "What's downloaded so far is kept. Resume whenever you're ready.",
                       theme::textDim);
            break;
        case DownloadState::failed: paintTitle(g, "The download didn't finish", errorMessage, theme::danger); break;
    }

    // Overview card: a big ring with the overall progress, and what's happening.
    {
        const auto card = overviewArea.toFloat();
        g.setColour(theme::card);
        g.fillRoundedRectangle(card, theme::cardRadius);
        g.setColour(theme::cardOutline);
        g.drawRoundedRectangle(card.reduced(0.5f), theme::cardRadius, 1.0f);

        auto content = card.reduced(16.0f);
        const auto ring = content.removeFromLeft(theme::progressRingSize)
                              .withSizeKeepingCentre(theme::progressRingSize, theme::progressRingSize);
        const auto ringColour = downloadState == DownloadState::failed ? theme::danger : theme::accent;
        drawProgressRing(g, ring, overall, theme::progressRingThickness, ringColour);
        g.setColour(theme::text);
        g.setFont(theme::font(24.0f, true));
        g.drawText(juce::String(juce::roundToInt(overall * 100.0f)) + "%", ring.translated(0.0f, -6.0f),
                   juce::Justification::centred, false);
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::wizardLabelHeight, true).withExtraKerningFactor(0.08f));
        g.drawText("OVERALL", ring.translated(0.0f, 18.0f), juce::Justification::centred, false);

        content.removeFromLeft(24.0f);
        auto text = content.withSizeKeepingCentre(content.getWidth(), 66.0f);

        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::wizardLabelHeight, true).withExtraKerningFactor(0.08f));
        g.drawText(qualityName.toUpperCase() + "  \xc2\xb7  " + juce::String(static_cast<int>(list.size())) +
                       (list.size() == 1 ? " MODEL" : " MODELS"),
                   text.removeFromTop(16.0f), juce::Justification::centredLeft, false);

        const auto totalBytes = getTotalSize(list);
        const auto doneBytes = static_cast<juce::int64>(static_cast<double>(totalBytes) * overall);
        g.setColour(theme::text);
        g.setFont(theme::font(19.0f, true));
        g.drawText(formatByteSize(doneBytes) + " of " + formatByteSize(totalBytes), text.removeFromTop(28.0f),
                   juce::Justification::centredLeft, true);

        juce::String status;
        switch (downloadState)
        {
            case DownloadState::running:
            {
                status = "Starting...";
                for (size_t i = 0; i < list.size() && i < progress.size(); ++i)
                    if (progress[i] < 1.0f)
                    {
                        status = "Downloading " + list[i].displayName + "...";
                        break;
                    }
                break;
            }
            case DownloadState::cancelling: status = "Stopping..."; break;
            case DownloadState::paused: status = "Paused"; break;
            case DownloadState::failed: status = "Stopped by an error"; break;
        }
        g.setColour(downloadState == DownloadState::failed ? theme::danger : theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawText(status, text, juce::Justification::centredLeft, true);
    }

    // The models, one row each.
    if (list.empty())
        return;
    const auto listCard = listArea.toFloat();
    g.setColour(theme::card);
    g.fillRoundedRectangle(listCard, theme::cardRadius);
    g.setColour(theme::cardOutline);
    g.drawRoundedRectangle(listCard.reduced(0.5f), theme::cardRadius, 1.0f);

    auto rows = listArea;
    for (size_t i = 0; i < list.size(); ++i)
    {
        auto row = rows.removeFromTop(theme::wizardModelRowHeight).toFloat();
        if (i > 0)
        {
            g.setColour(theme::cardDivider);
            g.fillRect(row.removeFromTop(1.0f).reduced(16.0f, 0.0f));
        }
        row = row.reduced(16.0f, 0.0f);

        const auto p = i < progress.size() ? progress[i] : 0.0f;
        const auto done = p >= 1.0f;
        const auto ring = row.removeFromLeft(theme::progressRingSmallSize)
                              .withSizeKeepingCentre(theme::progressRingSmallSize, theme::progressRingSmallSize);
        if (done)
        {
            g.setColour(theme::success.withAlpha(0.16f));
            g.fillEllipse(ring);
            drawTick(g, ring.reduced(7.0f, 7.5f), 1.8f, theme::success);
        }
        else
            drawProgressRing(g, ring, p, theme::progressRingSmallThickness, theme::accent);
        row.removeFromLeft(14.0f);

        juce::String status;
        if (done)
            status = "Installed";
        else if (p > 0.0f)
            status = juce::String(juce::roundToInt(p * 100.0f)) + "%";
        else
            status = downloadState == DownloadState::running ? "Waiting" : "Not started";

        auto statusArea = row.removeFromRight(90.0f);
        g.setColour(done ? theme::success : (p > 0.0f ? theme::text : theme::textDim));
        g.setFont(theme::font(13.0f, p > 0.0f && !done));
        g.drawText(status, statusArea, juce::Justification::centredRight, false);

        auto text = row.withSizeKeepingCentre(row.getWidth(), 34.0f);
        g.setColour(theme::text);
        g.setFont(theme::font(13.5f, true));
        g.drawText(list[i].displayName, text.removeFromTop(18.0f), juce::Justification::centredLeft, true);
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::wizardSmallHeight));
        g.drawText(list[i].sizeBytes > 0 ? formatByteSize(list[i].sizeBytes) : juce::String("Size unknown"), text,
                   juce::Justification::centredLeft, true);
    }
}

void StemsSetupWizard::paintDone(juce::Graphics& g) const
{
    const auto hero = heroArea.toFloat().withSizeKeepingCentre(theme::progressRingSize, theme::progressRingSize);
    g.setColour(theme::success.withAlpha(0.08f));
    g.fillEllipse(hero.expanded(14.0f));
    drawProgressRing(g, hero, 1.0f, theme::progressRingThickness, theme::success);
    drawTick(g, hero.withSizeKeepingCentre(38.0f, 30.0f), 4.0f, theme::success);

    const auto& list = getModels(selectedQuality);
    paintTitle(g, "Stems are ready",
               "The " + getQualityName(selectedQuality) + " models are installed (" +
                   formatByteSize(getTotalSize(list)) +
                   "). Drop a track here and split it into vocals, drums, bass and other.",
               theme::textDim);
}

} // namespace gedit::ui
