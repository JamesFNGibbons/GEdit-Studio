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

#include "UI/Sections/SectionSwitcher.h"

#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr int troughInset = 1; // segments sit this far inside the trough's outline

juce::String describe(Section section)
{
    const auto& info = getSectionInfo(section);
    return juce::String(info.name) + " (" + SectionSwitcher::getShortcut(section).getTextDescriptionWithIcons() +
           "): " + info.description;
}
} // namespace

// =============================================================================================
/** One segment: the section name, lit in the accent colour when it is the current section. The
    menu button (compact mode) is drawn as a field showing the current section, with a chevron. */
class SectionSwitcher::Segment : public juce::Button
{
public:
    Segment(const juce::String& name, bool isMenuButton) : juce::Button(name), menu(isMenuButton)
    {
        setWantsKeyboardFocus(false); // Space must keep reaching the app's play command
    }

    void paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const bool lit = getToggleState();

        if (menu)
        {
            // Styled like the other fields in the control bar.
            g.setColour(isMouseOver ? theme::controlHover : theme::control);
            g.fillRoundedRectangle(bounds, theme::cornerRadius);
            g.setColour(theme::outline);
            g.drawRoundedRectangle(bounds.reduced(0.5f), theme::cornerRadius, 1.0f);
        }
        else if (lit)
        {
            g.setColour(isButtonDown ? theme::accent.darker(0.15f) : theme::accent);
            g.fillRoundedRectangle(bounds, theme::cornerRadius);
        }
        else if (isMouseOver)
        {
            g.setColour(isButtonDown ? theme::control : theme::controlHover);
            g.fillRoundedRectangle(bounds, theme::cornerRadius);
        }

        auto textArea = getLocalBounds();
        if (menu)
        {
            // A small down chevron at the right edge.
            const auto chevron = textArea.removeFromRight(14).toFloat().withSizeKeepingCentre(7.0f, 4.0f);
            juce::Path p;
            p.startNewSubPath(chevron.getTopLeft());
            p.lineTo(chevron.getCentreX(), chevron.getBottom());
            p.lineTo(chevron.getTopRight());
            g.setColour(theme::textDim);
            g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            textArea.removeFromLeft(4);
        }

        g.setColour(menu ? theme::text : lit ? theme::textOnAccent : (isMouseOver ? theme::text : theme::textDim));
        g.setFont(theme::font(theme::sectionSwitcherFontHeight, lit || menu));
        g.drawFittedText(getButtonText(), textArea.reduced(2, 0),
                         menu ? juce::Justification::centredLeft : juce::Justification::centred, 1, 0.85f);
    }

private:
    bool menu;
};

// =============================================================================================
SectionSwitcher::SectionSwitcher()
{
    for (const auto& info : getAllSections())
    {
        auto& segment = segments[static_cast<size_t>(getSectionNumber(info.section) - 1)];
        segment = std::make_unique<Segment>(info.name, false);
        segment->setButtonText(info.name);
        segment->setTooltip(describe(info.section));
        segment->onClick = [this, section = info.section]
        {
            if (onSectionChosen)
                onSectionChosen(section);
        };
        addAndMakeVisible(*segment);
    }

    menuButton = std::make_unique<Segment>("Section", true);
    menuButton->onClick = [this] { showMenu(); };
    addChildComponent(*menuButton);

    setSection(Section::studio);
}

SectionSwitcher::~SectionSwitcher() = default;

void SectionSwitcher::setSection(Section section)
{
    current = section;
    for (const auto& info : getAllSections())
        segments[static_cast<size_t>(getSectionNumber(info.section) - 1)]->setToggleState(info.section == section,
                                                                                          juce::dontSendNotification);

    const auto& info = getSectionInfo(section);
    menuButton->setButtonText(info.name);
    menuButton->setTooltip("Section: " + describe(section) + " Click to switch to another section.");
    repaint();
}

void SectionSwitcher::setCompact(bool shouldBeCompact)
{
    if (compact == shouldBeCompact)
        return;
    compact = shouldBeCompact;
    for (auto& segment : segments)
        segment->setVisible(!compact);
    menuButton->setVisible(compact);
    resized();
    repaint();
}

int SectionSwitcher::getPreferredWidth(bool compactMode)
{
    return compactMode ? theme::sectionSwitcherCompactWidth
                       : numSections * theme::sectionSegmentWidth + 2 * troughInset;
}

juce::KeyPress SectionSwitcher::getShortcut(Section section)
{
    return juce::KeyPress('0' + getSectionNumber(section),
                          juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
}

void SectionSwitcher::showMenu()
{
    juce::PopupMenu menu;
    for (const auto& info : getAllSections())
    {
        juce::PopupMenu::Item item(info.name);
        item.itemID = getSectionNumber(info.section);
        item.isTicked = info.section == current;
        item.shortcutKeyDescription = getShortcut(info.section).getTextDescriptionWithIcons();
        menu.addItem(item);
    }

    juce::Component::SafePointer<SectionSwitcher> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(menuButton.get()),
                       [safe](int result)
                       {
                           if (safe == nullptr)
                               return;
                           if (const auto section = sectionFromNumber(result); section && safe->onSectionChosen)
                               safe->onSectionChosen(*section);
                       });
}

void SectionSwitcher::resized()
{
    menuButton->setBounds(getLocalBounds());

    auto area = getLocalBounds().reduced(troughInset);
    const auto width = area.getWidth() / numSections;
    for (size_t i = 0; i < segments.size(); ++i)
        segments[i]->setBounds(i + 1 == segments.size() ? area : area.removeFromLeft(width));
}

void SectionSwitcher::paint(juce::Graphics& g)
{
    if (compact)
        return; // the menu button fills the whole switcher

    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::sectionSwitcherTrough);
    g.fillRoundedRectangle(bounds, theme::cornerRadius + 1.0f);
    g.setColour(theme::outline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), theme::cornerRadius + 1.0f, 1.0f);

    // Faint separators between unlit neighbours.
    g.setColour(theme::control);
    for (size_t i = 1; i < segments.size(); ++i)
        if (!segments[i - 1]->getToggleState() && !segments[i]->getToggleState())
            g.fillRect(segments[i]->getX(), segments[i]->getY() + 4, 1, segments[i]->getHeight() - 8);
}

} // namespace gedit::ui
