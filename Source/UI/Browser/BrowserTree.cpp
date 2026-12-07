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

#include "BrowserTree.h"
#include "UI/Theme.h"

namespace gedit::ui::browser
{

namespace
{
/** Upper bound on entries listed per folder, so a pathological folder can't freeze the UI. */
constexpr int maxEntriesPerFolder = 5000;

/** macOS packages that look like folders but aren't worth browsing into. */
bool isPackage(const juce::File& dir)
{
    static const juce::StringArray packageExtensions{
        ".app",    ".bundle", ".framework",     ".plugin",       ".component", ".vst",  ".vst3",
        ".logicx", ".band",   ".photoslibrary", ".musiclibrary", ".tvlibrary", ".kext", ".pkg"};
    return packageExtensions.contains(dir.getFileExtension(), true);
}

void paintFolderIcon(juce::Graphics& g, juce::Rectangle<float> r)
{
    r = r.withSizeKeepingCentre(12.0f, 9.0f);
    juce::Path p;
    p.startNewSubPath(r.getX(), r.getBottom());
    p.lineTo(r.getX(), r.getY());
    p.lineTo(r.getX() + 4.5f, r.getY());
    p.lineTo(r.getX() + 6.0f, r.getY() + 1.5f);
    p.lineTo(r.getRight(), r.getY() + 1.5f);
    p.lineTo(r.getRight(), r.getBottom());
    p.closeSubPath();
    g.setColour(theme::textDim);
    g.strokePath(p, juce::PathStrokeType(1.0f));
}

void paintAudioIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    // A tiny waveform: five vertical bars of varying height.
    static constexpr float heights[] = {0.35f, 0.8f, 1.0f, 0.55f, 0.3f};
    r = r.withSizeKeepingCentre(11.0f, 10.0f);
    g.setColour(colour);
    for (int i = 0; i < 5; ++i)
    {
        const auto h = r.getHeight() * heights[i];
        g.fillRect(r.getX() + static_cast<float>(i) * 2.4f, r.getCentreY() - h * 0.5f, 1.3f, h);
    }
}
} // namespace

//==============================================================================================
/** Invisible root: owns the top-level rows. */
class BrowserTree::RootItem : public juce::TreeViewItem
{
public:
    bool mightContainSubItems() override { return true; }
    bool canBeSelected() const override { return false; }
};

//==============================================================================================
/** One folder or audio file. Folders list their contents the first time they're opened. */
class BrowserTree::FileItem : public juce::TreeViewItem
{
public:
    FileItem(BrowserTree& o, const juce::File& f, bool folder, juce::String detailText = {})
        : owner(o),
          file(f),
          isFolder(folder),
          detail(std::move(detailText))
    {
        setDrawsInLeftMargin(true); // so the selection highlight spans the whole row
    }

    bool mightContainSubItems() override { return isFolder; }
    juce::String getUniqueName() const override { return file.getFullPathName(); }
    int getItemHeight() const override { return rowHeight; }
    juce::String getTooltip() override { return file.getFullPathName(); }

    void itemOpennessChanged(bool isNowOpen) override
    {
        if (isNowOpen && !loaded)
        {
            loaded = true;
            addFolderContents(*this, file, owner);
        }
    }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        auto r = juce::Rectangle<int>(0, 0, width, height);
        const auto iconArea = r.removeFromLeft(16).toFloat();

        if (isFolder)
            paintFolderIcon(g, iconArea);
        else
            paintAudioIcon(g, iconArea, isSelected() ? theme::accent : theme::textDim);

        r.removeFromLeft(3);
        const auto font = theme::font(12.0f);
        g.setFont(font);
        g.setColour(theme::text);

        const auto name = file.getFileName();
        const auto nameWidth = juce::jmin(r.getWidth(), juce::GlyphArrangement::getStringWidthInt(font, name) + 2);
        g.drawText(name, r.removeFromLeft(nameWidth), juce::Justification::centredLeft, true);

        if (detail.isNotEmpty() && r.getWidth() > 20)
        {
            g.setColour(theme::textDim);
            g.setFont(theme::font(11.0f));
            g.drawText(detail, r.withTrimmedLeft(6).withTrimmedRight(4), juce::Justification::centredLeft, true);
        }
    }

    void paintOpenCloseButton(juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour,
                              bool isMouseOver) override
    {
        // A small solid triangle: pointing right when closed, down when open.
        const auto c = area.getCentre();
        constexpr float s = 3.5f;
        juce::Path p;
        if (isOpen())
            p.addTriangle(c.x - s, c.y - s * 0.6f, c.x + s, c.y - s * 0.6f, c.x, c.y + s * 0.8f);
        else
            p.addTriangle(c.x - s * 0.6f, c.y - s, c.x - s * 0.6f, c.y + s, c.x + s * 0.8f, c.y);
        g.setColour(isMouseOver ? theme::text : theme::textDim);
        g.fillPath(p);
    }

    void paintHorizontalConnectingLine(juce::Graphics&, const juce::Line<float>&) override {}
    void paintVerticalConnectingLine(juce::Graphics&, const juce::Line<float>&) override {}

    void itemSelectionChanged(bool isNowSelected) override
    {
        if (isNowSelected)
            owner.itemSelected(file);
    }

    void itemDoubleClicked(const juce::MouseEvent&) override
    {
        if (isFolder)
            setOpen(!isOpen());
        else
            owner.itemChosen(file);
    }

    juce::var getDragSourceDescription() override
    {
        // The arrangement view accepts "file:<path>" descriptions.
        if (isFolder)
            return {};
        return juce::String("file:" + file.getFullPathName());
    }

    /** List `dir`'s sub-folders and audio files into `parent`, folders first, natural order. */
    static void addFolderContents(juce::TreeViewItem& parent, const juce::File& dir, BrowserTree& tree)
    {
        juce::Array<juce::File> folders, files;
        const auto what = juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles;

        for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*", what))
        {
            const auto f = entry.getFile();
            if (entry.isDirectory())
            {
                if (!isPackage(f))
                    folders.add(f);
            }
            else if (tree.isAudioFile(f))
            {
                files.add(f);
            }

            if (folders.size() + files.size() >= maxEntriesPerFolder)
                break;
        }

        const auto byName = [](const juce::File& a, const juce::File& b)
        { return a.getFileName().compareNatural(b.getFileName()) < 0; };
        std::sort(folders.begin(), folders.end(), byName);
        std::sort(files.begin(), files.end(), byName);

        for (const auto& f : folders)
            parent.addSubItem(new FileItem(tree, f, true));
        for (const auto& f : files)
            parent.addSubItem(new FileItem(tree, f, false));
    }

    const juce::File& getFile() const noexcept { return file; }

private:
    BrowserTree& owner;
    const juce::File file;
    const bool isFolder;
    const juce::String detail;
    bool loaded = false;
};

//==============================================================================================
BrowserTree::BrowserTree()
{
    setRootItemVisible(false);
    setIndentSize(12);
    setDefaultOpenness(false);
    setMultiSelectEnabled(false);
    setWantsKeyboardFocus(true);

    setColour(backgroundColourId, theme::panel);
    setColour(linesColourId, juce::Colours::transparentBlack);
    setColour(dragAndDropIndicatorColourId, theme::accent);
    setColour(selectedItemBackgroundColourId, theme::control);
    setColour(oddItemsColourId, juce::Colours::transparentBlack);
    setColour(evenItemsColourId, juce::Colours::transparentBlack);

    auto& vp = *getViewport();
    vp.setScrollBarThickness(8);
    vp.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, theme::control);
    vp.getHorizontalScrollBar().setColour(juce::ScrollBar::thumbColourId, theme::control);
}

BrowserTree::~BrowserTree() { setRootItem(nullptr); }

void BrowserTree::setAudioWildcard(const juce::String& wildcard)
{
    audioFilter = std::make_unique<juce::WildcardFileFilter>(wildcard, juce::String(), "Audio files");
}

bool BrowserTree::isAudioFile(const juce::File& f) const
{
    return audioFilter != nullptr && audioFilter->isFileSuitable(f);
}

void BrowserTree::setRoot(std::unique_ptr<juce::TreeViewItem> newRoot)
{
    setRootItem(nullptr);
    root = std::move(newRoot);
    setRootItem(root.get());
    if (root != nullptr)
        root->setOpen(true);
    getViewport()->setViewPosition(0, 0);
    repaint();
}

void BrowserTree::showFolder(const juce::File& folder)
{
    searchRoot = juce::File();
    auto newRoot = std::make_unique<RootItem>();
    if (folder.isDirectory())
        FileItem::addFolderContents(*newRoot, folder, *this);
    setRoot(std::move(newRoot));
}

void BrowserTree::showSearchResults(const juce::File& rootFolder)
{
    searchRoot = rootFolder;
    setRoot(std::make_unique<RootItem>());
}

void BrowserTree::addSearchResults(const juce::Array<juce::File>& files)
{
    if (root == nullptr || files.isEmpty())
        return;

    for (const auto& f : files)
    {
        // Show where the hit lives, relative to the place being searched.
        auto where = f.getParentDirectory().getRelativePathFrom(searchRoot);
        if (where == ".")
            where = {};
        root->addSubItem(new FileItem(*this, f, false, where));
    }
    repaint();
}

int BrowserTree::getNumSearchResults() const { return root != nullptr ? root->getNumSubItems() : 0; }

void BrowserTree::setEmptyText(const juce::String& text)
{
    if (text != emptyText)
    {
        emptyText = text;
        repaint();
    }
}

void BrowserTree::selectFirstRow()
{
    if (root != nullptr && root->getNumSubItems() > 0)
    {
        auto* first = root->getSubItem(0);
        first->setSelected(true, true);
        scrollToKeepItemVisible(first);
    }
}

juce::File BrowserTree::getSelectedFile() const
{
    if (auto* item = dynamic_cast<FileItem*>(getSelectedItem(0)))
        return item->getFile();
    return {};
}

void BrowserTree::itemSelected(const juce::File& f)
{
    if (onSelectionChanged)
        onSelectionChanged(f);
}

void BrowserTree::itemChosen(const juce::File& f)
{
    if (onFileChosen && isAudioFile(f))
        onFileChosen(f);
}

bool BrowserTree::keyPressed(const juce::KeyPress& key)
{
    // Enter on an audio file loads it; on a folder it toggles (TreeView's default).
    if (key == juce::KeyPress::returnKey)
    {
        const auto f = getSelectedFile();
        if (isAudioFile(f))
        {
            itemChosen(f);
            return true;
        }
    }
    return juce::TreeView::keyPressed(key);
}

void BrowserTree::updateSelectionColour()
{
    setColour(selectedItemBackgroundColourId, hasKeyboardFocus(true) ? theme::accent.withAlpha(0.28f) : theme::control);
    repaint();
}

void BrowserTree::paint(juce::Graphics& g) { g.fillAll(theme::panel); }

void BrowserTree::paintOverChildren(juce::Graphics& g)
{
    if (emptyText.isNotEmpty() && (root == nullptr || root->getNumSubItems() == 0))
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(12.0f));
        g.drawFittedText(emptyText, getLocalBounds().reduced(8), juce::Justification::centred, 3);
    }
}

} // namespace gedit::ui::browser
