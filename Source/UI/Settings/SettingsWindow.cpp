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

#include "UI/Settings/SettingsWindow.h"

#include "UI/Settings/SettingsPageList.h"
#include "UI/Theme.h"
#include "UI/Widgets/Icons.h"

#include <vector>

namespace gedit::ui
{

namespace
{
/** One page's entry in the sidebar: its icon and title, highlighted when selected. */
class SidebarButton : public juce::Button
{
public:
    explicit SidebarButton(const SettingsPageInfo& info) : juce::Button(info.title), icon(icons::byName(info.iconName))
    {
        setClickingTogglesState(false);
        setTooltip("Show the " + info.title + " settings");
    }

    void paintButton(juce::Graphics& g, bool isHighlighted, bool isDown) override
    {
        auto area = getLocalBounds().toFloat().reduced(6.0f, 2.0f);
        if (getToggleState())
            g.setColour(theme::settingsSidebarSelected);
        else if (isHighlighted || isDown)
            g.setColour(theme::settingsSidebarHover);
        else
            g.setColour(juce::Colours::transparentBlack);
        g.fillRoundedRectangle(area, theme::cornerRadius);

        const auto textColour = getToggleState() ? theme::accent : theme::text;
        auto row = area.reduced(10.0f, 0.0f);
        if (!icon.isEmpty())
        {
            const auto iconArea = row.removeFromLeft(theme::settingsIconSize)
                                      .withSizeKeepingCentre(theme::settingsIconSize, theme::settingsIconSize);
            g.setColour(textColour);
            icons::draw(g, icon, iconArea);
            row.removeFromLeft(10.0f);
        }
        g.setColour(textColour);
        g.setFont(theme::font(theme::settingsTextHeight, getToggleState()));
        g.drawText(getButtonText(), row, juce::Justification::centredLeft, true);
    }

private:
    juce::Path icon;
};
} // namespace

// --- content ---------------------------------------------------------------------------------
class SettingsWindow::Content : public juce::Component
{
public:
    Content()
    {
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(8);
        addAndMakeVisible(viewport);
        setSize(theme::settingsWindowWidth, theme::settingsWindowHeight);
    }

    ~Content() override { viewport.setViewedComponent(nullptr, false); }

    bool addPage(std::unique_ptr<SettingsPage> page)
    {
        if (page == nullptr || !list.add(page->getInfo()))
            return false;

        auto button = std::make_unique<SidebarButton>(page->getInfo());
        const auto index = static_cast<int>(pages.size());
        button->onClick = [this, index] { select(index); };
        addAndMakeVisible(*button);

        page->onContentHeightChanged = [this] { layoutPage(); };
        pages.push_back(std::move(page));
        buttons.push_back(std::move(button));

        if (current < 0)
            select(0);
        resized();
        return true;
    }

    void select(int index)
    {
        if (index < 0 || index >= list.size())
            return;

        current = index;
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i]->setToggleState(static_cast<int>(i) == current, juce::dontSendNotification);

        auto& page = *pages[static_cast<size_t>(current)];
        viewport.setViewedComponent(&page, false);
        viewport.setViewPosition(0, 0);
        layoutPage();
        page.pageShown();
        repaint();
    }

    void show(const juce::String& id) { select(list.resolve(id, current)); }

    juce::String getCurrentPageId() const { return current >= 0 ? list[current].id : juce::String(); }

    SettingsPage* findPage(const juce::String& id) const
    {
        if (const auto index = list.indexOf(id))
            return pages[static_cast<size_t>(*index)].get();
        return nullptr;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::panel);

        const auto sidebar = getLocalBounds().removeFromLeft(theme::settingsSidebarWidth);
        g.setColour(theme::settingsSidebar);
        g.fillRect(sidebar);
        g.setColour(theme::outline);
        g.fillRect(sidebar.getRight() - 1, 0, 1, getHeight());

        if (current >= 0)
        {
            g.setColour(theme::text);
            g.setFont(theme::font(theme::settingsTitleHeight, true));
            g.drawText(list[current].title, titleArea, juce::Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto sidebar = area.removeFromLeft(theme::settingsSidebarWidth);
        sidebar.removeFromTop(theme::settingsPadding / 2);
        for (auto& button : buttons)
            button->setBounds(sidebar.removeFromTop(theme::settingsSidebarItemHeight));

        area.reduce(theme::settingsPadding, 0);
        area.removeFromTop(theme::settingsPadding / 2);
        titleArea = area.removeFromTop(static_cast<int>(theme::settingsTitleHeight) + theme::settingsPadding);
        area.removeFromBottom(theme::settingsPadding / 2);
        viewport.setBounds(area);
        layoutPage();
    }

private:
    /** Sizes the current page to the viewport's width and the larger of its own and the viewport's height. */
    void layoutPage()
    {
        if (current < 0 || viewport.getWidth() <= 0)
            return;

        auto& page = *pages[static_cast<size_t>(current)];
        auto width = viewport.getWidth();
        auto wanted = page.getContentHeight(width);
        if (wanted > viewport.getHeight())
        {
            width -= viewport.getScrollBarThickness();
            wanted = page.getContentHeight(width);
        }
        page.setSize(width, juce::jmax(wanted, viewport.getHeight()));
    }

    SettingsPageList list;
    std::vector<std::unique_ptr<SettingsPage>> pages;
    std::vector<std::unique_ptr<SidebarButton>> buttons;
    int current = -1;

    juce::Viewport viewport;
    juce::Rectangle<int> titleArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Content)
};

// --- window ----------------------------------------------------------------------------------
SettingsWindow::SettingsWindow() : juce::DocumentWindow("Settings", theme::panel, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);
    content = new Content();
    setContentOwned(content, true);
    setResizable(true, false);
    setResizeLimits(theme::settingsWindowMinWidth, theme::settingsWindowMinHeight, 4000, 4000);
}

SettingsWindow::~SettingsWindow() = default;

bool SettingsWindow::addPage(std::unique_ptr<SettingsPage> page) { return content->addPage(std::move(page)); }

void SettingsWindow::showPage(const juce::String& id, juce::Component* centreAround)
{
    content->show(id);

    if (!hasBeenPositioned)
    {
        hasBeenPositioned = true;
        centreAroundComponent(centreAround, getWidth(), getHeight());
    }
    setVisible(true);
    toFront(true);
}

juce::String SettingsWindow::getCurrentPageId() const { return content->getCurrentPageId(); }

SettingsPage* SettingsWindow::findPage(const juce::String& id) const { return content->findPage(id); }

void SettingsWindow::closeButtonPressed() { setVisible(false); }

bool SettingsWindow::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        closeButtonPressed();
        return true;
    }
    return juce::DocumentWindow::keyPressed(key);
}

} // namespace gedit::ui
