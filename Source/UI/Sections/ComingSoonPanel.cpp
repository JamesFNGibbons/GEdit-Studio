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

#include "UI/Sections/ComingSoonPanel.h"

#include "UI/Sections/SectionSwitcher.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr int badgeHeight = 18, badgeWidth = 96;
constexpr int titleHeight = 38;
constexpr int descriptionHeight = 40; // room for two lines in a narrow window
constexpr int hintHeight = 16;
constexpr int maxTextWidth = 560;
constexpr int waveStep = 4, waveBarWidth = 2; // pixels between bar starts, and each bar's width
} // namespace

ComingSoonPanel::ComingSoonPanel(Section s) : section(s)
{
    backButton.setColour(juce::TextButton::buttonColourId, theme::accent);
    backButton.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);
    backButton.setWantsKeyboardFocus(false); // Space must keep reaching the app's play command
    backButton.setTooltip("Back to Studio (" +
                          SectionSwitcher::getShortcut(Section::studio).getTextDescriptionWithIcons() +
                          "): the arrangement, browser and mixer.");
    backButton.onClick = [this]
    {
        if (onBackToStudio)
            onBackToStudio();
    };
    addAndMakeVisible(backButton);
}

void ComingSoonPanel::resized()
{
    const auto bounds = getLocalBounds();
    const auto textWidth = juce::jmin(maxTextWidth, bounds.getWidth() - 40);
    constexpr int blockHeight =
        badgeHeight + 14 + titleHeight + 6 + descriptionHeight + 18 + theme::comingSoonButtonHeight + 12 + hintHeight;

    auto block = bounds.withSizeKeepingCentre(textWidth, blockHeight);
    badgeArea = block.removeFromTop(badgeHeight).withSizeKeepingCentre(badgeWidth, badgeHeight);
    block.removeFromTop(14);
    titleArea = block.removeFromTop(titleHeight);
    block.removeFromTop(6);
    descriptionArea = block.removeFromTop(descriptionHeight);
    block.removeFromTop(18);
    backButton.setBounds(block.removeFromTop(theme::comingSoonButtonHeight)
                             .withSizeKeepingCentre(theme::comingSoonButtonWidth, theme::comingSoonButtonHeight));
    block.removeFromTop(12);
    hintArea = block.removeFromTop(hintHeight);

    // A faint, mirrored waveform across the middle of the panel: a sum of slow sines shaped by an
    // envelope that fades out at both edges. Deterministic, so it looks the same every time.
    wave.clear();
    const auto centreY = static_cast<float>(bounds.getCentreY());
    const auto maxHalfHeight = static_cast<float>(bounds.getHeight()) * 0.22f;
    const auto width = static_cast<float>(juce::jmax(1, bounds.getWidth()));
    for (int x = 0; x < bounds.getWidth(); x += waveStep)
    {
        const auto t = static_cast<float>(x) / width;
        const auto envelope = std::sin(t * juce::MathConstants<float>::pi);
        const auto shape = 0.55f + 0.25f * std::sin(t * 37.0f) + 0.12f * std::sin(t * 91.0f + 1.3f) +
                           0.08f * std::sin(t * 213.0f + 0.4f);
        const auto half = juce::jmax(1.0f, maxHalfHeight * envelope * std::abs(shape));
        wave.addRectangle(static_cast<float>(x), centreY - half, static_cast<float>(waveBarWidth), half * 2.0f);
    }
}

void ComingSoonPanel::paint(juce::Graphics& g)
{
    g.fillAll(theme::comingSoonBackground);

    g.setColour(theme::comingSoonWave);
    g.fillPath(wave);

    // Soften the waveform behind the text so it stays readable: an elliptical fade that reaches
    // nothing at the edges of the text block, so it has no visible border.
    const auto textBlock =
        titleArea.getUnion(descriptionArea).getUnion(hintArea).getUnion(badgeArea).expanded(60, 30).toFloat();
    const auto centre = textBlock.getCentre();
    juce::ColourGradient fade(theme::comingSoonBackground, centre, theme::comingSoonBackground.withAlpha(0.0f),
                              centre.translated(textBlock.getWidth() * 0.5f, 0.0f), true);
    fade.addColour(0.6, theme::comingSoonBackground.withAlpha(0.85f));
    g.setFillType(juce::FillType(fade).transformed(juce::AffineTransform::scale(
        1.0f, textBlock.getHeight() / juce::jmax(1.0f, textBlock.getWidth()), centre.x, centre.y)));
    g.fillRect(textBlock);

    const auto& info = getSectionInfo(section);

    // "Coming soon" pill.
    const auto badge = badgeArea.toFloat();
    g.setColour(theme::comingSoonBadge);
    g.fillRoundedRectangle(badge, badge.getHeight() * 0.5f);
    g.setColour(theme::accent.withAlpha(0.6f));
    g.drawRoundedRectangle(badge.reduced(0.5f), badge.getHeight() * 0.5f, 1.0f);
    g.setColour(theme::accent);
    g.setFont(theme::font(theme::comingSoonBadgeHeight, true).withExtraKerningFactor(0.12f));
    g.drawText("COMING SOON", badgeArea, juce::Justification::centred, false);

    g.setColour(theme::text);
    g.setFont(theme::font(theme::comingSoonTitleHeight, true));
    g.drawText(info.name, titleArea, juce::Justification::centred, true);

    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::comingSoonTextHeight));
    g.drawFittedText(info.description, descriptionArea, juce::Justification::centredTop, 2, 1.0f);

    g.setColour(theme::textDim.withAlpha(0.7f));
    g.setFont(theme::font(11.0f));
    g.drawText("Playback and your selection carry on while you're here.", hintArea, juce::Justification::centred, true);
}

} // namespace gedit::ui
