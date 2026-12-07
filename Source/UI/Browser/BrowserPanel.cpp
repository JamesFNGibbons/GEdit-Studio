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

#include "BrowserPanel.h"
#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr int maxSearchResults = 2000;
constexpr int timerIntervalMs = 50;
constexpr int searchDebounceTicksAfterTyping = 4; // ~200 ms
constexpr int placesRowHeight = 18;
constexpr int placesHeaderHeight = 18;
constexpr int previewStripHeight = 40;
constexpr int statusLineHeight = 16;

const char* const keyUserPlaces = "browserUserPlaces";
const char* const keySelectedPlace = "browserSelectedPlace";
const char* const keyPreview = "browserPreviewOnSelect";

juce::String ellipsis() { return juce::String::fromUTF8("\xe2\x80\xa6"); }
} // namespace

//==============================================================================================
/** Arrow down / Enter in the search field jumps into the results; Escape clears the search. */
class BrowserPanel::SearchKeyListener : public juce::KeyListener
{
public:
    explicit SearchKeyListener(BrowserPanel& p) : panel(p) {}

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        if (key == juce::KeyPress::downKey || key == juce::KeyPress::returnKey)
        {
            panel.tree.grabKeyboardFocus();
            if (panel.tree.getSelectedFile() == juce::File())
                panel.tree.selectFirstRow();
            return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            if (panel.searchBox.isEmpty())
                panel.tree.grabKeyboardFocus();
            else
                panel.searchBox.clear(); // onTextChange refreshes the tree
            return true;
        }
        return false;
    }

private:
    BrowserPanel& panel;
};

//==============================================================================================
BrowserPanel::BrowserPanel(engine::AudioEngine& e) : engine(e), previewStrip(e.getFormatManager())
{
    // --- search field -------------------------------------------------------------------------
    searchBox.setFont(theme::font(12.0f));
    searchBox.setTextToShowWhenEmpty(
        "Search (" + juce::KeyPress('f', juce::ModifierKeys::commandModifier, 0).getTextDescriptionWithIcons() + ")",
        theme::textDim);
    searchBox.setIndents(6, 2);
    searchBox.setSelectAllWhenFocused(true);
    searchBox.setColour(juce::TextEditor::backgroundColourId, theme::control);
    searchBox.setColour(juce::TextEditor::textColourId, theme::text);
    searchBox.setColour(juce::TextEditor::highlightColourId, theme::accent.withAlpha(0.35f));
    searchBox.setColour(juce::TextEditor::highlightedTextColourId, theme::text);
    searchBox.setColour(juce::CaretComponent::caretColourId, theme::accent);
    searchBox.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    searchBox.setColour(juce::TextEditor::focusedOutlineColourId, theme::accent);
    searchBox.onTextChange = [this]
    {
        searchDebounceTicks = searchDebounceTicksAfterTyping;
        if (!isSearchMode())
            refreshContents(); // cleared: go straight back to the folder view
    };
    searchKeys = std::make_unique<SearchKeyListener>(*this);
    searchBox.addKeyListener(searchKeys.get());
    addAndMakeVisible(searchBox);

    // --- preview toggle -----------------------------------------------------------------------
    previewButton.onClick = [this]
    {
        updatePreview();
        saveSettings();
    };
    addAndMakeVisible(previewButton);

    // --- places -------------------------------------------------------------------------------
    placesList.setModel(this);
    placesList.setRowHeight(placesRowHeight);
    placesList.setColour(juce::ListBox::backgroundColourId, theme::laneBackground);
    placesList.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    placesList.getViewport()->setScrollBarThickness(6);
    placesList.getViewport()->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, theme::control);
    addAndMakeVisible(placesList);

    // --- tree ---------------------------------------------------------------------------------
    tree.setAudioWildcard(engine.getFormatManager().getWildcardForAllFormats());
    tree.onSelectionChanged = [this](const juce::File& f) { selectionChanged(f); };
    tree.onFileChosen = [this](const juce::File& f)
    {
        if (onFileChosen)
            onFileChosen(f);
    };
    addAndMakeVisible(tree);

    addAndMakeVisible(previewStrip);

    loadSettings();
    placesList.updateContent();
    placesList.selectRow(currentPlace, true, true);
    refreshContents();

    startTimer(timerIntervalMs);
}

BrowserPanel::~BrowserPanel()
{
    stopTimer();
    search.cancel();
    searchBox.removeKeyListener(searchKeys.get());
    placesList.setModel(nullptr);
}

void BrowserPanel::focusSearch()
{
    searchBox.grabKeyboardFocus();
    searchBox.selectAll();
}

//==============================================================================================
void BrowserPanel::paint(juce::Graphics& g)
{
    g.fillAll(theme::panel);

    // Header strip.
    g.setColour(theme::panelRaised);
    g.fillRect(getLocalBounds().removeFromTop(theme::panelHeaderHeight));

    // Places column title.
    const auto placesBounds = placesList.getBounds();
    const auto title = juce::Rectangle<int>(placesBounds.getX(), placesBounds.getY() - placesHeaderHeight,
                                            placesBounds.getWidth(), placesHeaderHeight);
    g.setColour(theme::laneBackground);
    g.fillRect(title);
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.0f, true));
    g.drawText("PLACES", title.reduced(6, 0), juce::Justification::centredLeft);

    // Separators.
    g.setColour(theme::outline);
    g.fillRect(0, theme::panelHeaderHeight - 1, getWidth(), 1);
    g.fillRect(placesBounds.getRight(), theme::panelHeaderHeight, 1, previewStrip.getY() - theme::panelHeaderHeight);

    // Search status under the tree.
    if (isSearchMode())
    {
        const auto status = juce::Rectangle<int>(tree.getX(), tree.getBottom(), tree.getWidth(), statusLineHeight);
        g.setColour(theme::panelRaised);
        g.fillRect(status);
        g.setColour(theme::textDim);
        g.setFont(theme::font(11.0f));
        g.drawText(searchStatusText(), status.reduced(6, 0), juce::Justification::centredLeft, true);
    }
}

void BrowserPanel::resized()
{
    auto r = getLocalBounds();

    auto header = r.removeFromTop(theme::panelHeaderHeight).reduced(3, 2).withTrimmedBottom(1);
    previewButton.setBounds(header.removeFromRight(22));
    header.removeFromRight(3);
    searchBox.setBounds(header);

    previewStrip.setBounds(r.removeFromBottom(previewStripHeight));

    const auto placesWidth = juce::jlimit(72, 130, juce::roundToInt(static_cast<float>(r.getWidth()) * 0.34f));
    auto placesArea = r.removeFromLeft(placesWidth);
    placesArea.removeFromTop(placesHeaderHeight);
    placesList.setBounds(placesArea);
    r.removeFromLeft(1); // separator

    if (isSearchMode())
        r.removeFromBottom(statusLineHeight);
    tree.setBounds(r);
}

bool BrowserPanel::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress('f', juce::ModifierKeys::commandModifier, 0))
    {
        focusSearch();
        return true;
    }
    return false;
}

//==============================================================================================
// Places
int BrowserPanel::getNumRows() { return static_cast<int>(places.size()) + 1; } // + "Add Folder..."

void BrowserPanel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    auto r = juce::Rectangle<int>(0, 0, width, height);

    if (row == addFolderRow())
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(11.0f));
        g.drawText("+ Add Folder" + ellipsis(), r.reduced(6, 0), juce::Justification::centredLeft, true);
        return;
    }

    if (!juce::isPositiveAndBelow(row, static_cast<int>(places.size())))
        return;

    const auto& place = places[static_cast<size_t>(row)];

    // Selected place: raised row with an accent tick at the left edge.
    if (selected)
    {
        g.setColour(theme::control);
        g.fillRect(r);
        g.setColour(theme::accent);
        g.fillRect(r.removeFromLeft(2));
    }
    else
    {
        r.removeFromLeft(2);
    }

    const bool missing = !place.folder.isDirectory();
    g.setColour(missing ? theme::textDim.withAlpha(0.5f) : (selected ? theme::text : theme::text.withAlpha(0.85f)));
    g.setFont(theme::font(12.0f));
    g.drawText(place.name, r.reduced(5, 0), juce::Justification::centredLeft, true);
}

juce::String BrowserPanel::getTooltipForRow(int row)
{
    if (row == addFolderRow())
        return "Add a folder to Places";
    if (juce::isPositiveAndBelow(row, static_cast<int>(places.size())))
        return places[static_cast<size_t>(row)].folder.getFullPathName();
    return {};
}

void BrowserPanel::listBoxItemClicked(int row, const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showPlaceMenu(row);
        return;
    }
    if (row == addFolderRow())
        addFolder();
}

void BrowserPanel::returnKeyPressed(int lastRowSelected)
{
    if (lastRowSelected == addFolderRow())
        addFolder();
    else
        tree.grabKeyboardFocus();
}

void BrowserPanel::selectedRowsChanged(int lastRowSelected)
{
    // "Add Folder..." is an action, not a place: keep the previous place selected.
    if (lastRowSelected < 0 || lastRowSelected >= addFolderRow())
    {
        placesList.selectRow(currentPlace, true, true);
        return;
    }
    if (lastRowSelected != currentPlace)
        selectPlace(lastRowSelected);
}

void BrowserPanel::selectPlace(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(places.size())))
        return;

    currentPlace = index;
    if (placesList.getSelectedRow() != index)
        placesList.selectRow(index, true, true);

    refreshContents();
    saveSettings();
}

void BrowserPanel::showPlaceMenu(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(places.size())))
        return;

    const auto place = places[static_cast<size_t>(row)];

    juce::PopupMenu menu;
    menu.addItem("Show in Finder", place.folder.isDirectory(), false,
                 [folder = place.folder] { folder.revealToUser(); });
    if (place.userAdded)
    {
        menu.addSeparator();
        menu.addItem("Remove from Places",
                     [safe = juce::Component::SafePointer<BrowserPanel>(this), row]
                     {
                         if (safe != nullptr)
                             safe->removePlace(row);
                     });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
}

void BrowserPanel::addFolder()
{
    chooser = std::make_unique<juce::FileChooser>("Add Folder to Places", currentFolder());
    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;

    chooser->launchAsync(flags,
                         [safe = juce::Component::SafePointer<BrowserPanel>(this)](const juce::FileChooser& fc)
                         {
                             if (safe == nullptr)
                                 return;

                             const auto folder = fc.getResult();
                             if (!folder.isDirectory())
                             {
                                 safe->placesList.selectRow(safe->currentPlace, true, true);
                                 return;
                             }

                             auto& list = safe->places;
                             const auto existing = std::find_if(list.begin(), list.end(),
                                                                [&](const Place& p) { return p.folder == folder; });
                             if (existing != list.end())
                             {
                                 safe->selectPlace(static_cast<int>(std::distance(list.begin(), existing)));
                                 return;
                             }

                             list.push_back({folder.getFileName(), folder, true});
                             safe->placesList.updateContent();
                             safe->selectPlace(static_cast<int>(list.size()) - 1);
                             safe->saveSettings();
                         });
}

void BrowserPanel::removePlace(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(places.size())) ||
        !places[static_cast<size_t>(index)].userAdded)
        return;

    places.erase(places.begin() + index);
    placesList.updateContent();

    if (currentPlace >= index)
        currentPlace = juce::jmax(0, currentPlace - (currentPlace == index ? 0 : 1));
    currentPlace = juce::jmin(currentPlace, static_cast<int>(places.size()) - 1);

    placesList.selectRow(currentPlace, true, true);
    refreshContents();
    saveSettings();
    placesList.repaint();
}

juce::File BrowserPanel::currentFolder() const
{
    if (juce::isPositiveAndBelow(currentPlace, static_cast<int>(places.size())))
        return places[static_cast<size_t>(currentPlace)].folder;
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory);
}

//==============================================================================================
// Settings
void BrowserPanel::loadSettings()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "GEdit Studio";
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile>(options);

    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    places = {
        {"Music", juce::File::getSpecialLocation(juce::File::userMusicDirectory), false},
        {"Downloads", home.getChildFile("Downloads"), false},
        {"Desktop", juce::File::getSpecialLocation(juce::File::userDesktopDirectory), false},
        {"Home", home, false},
    };

    for (const auto& path : juce::StringArray::fromLines(settings->getValue(keyUserPlaces)))
    {
        if (!juce::File::isAbsolutePath(path))
            continue;
        const juce::File folder(path);
        // Missing folders (e.g. an unplugged drive) stay listed, drawn dimmed.
        places.push_back({folder.getFileName(), folder, true});
    }

    const juce::File selected(juce::File::isAbsolutePath(settings->getValue(keySelectedPlace))
                                  ? juce::File(settings->getValue(keySelectedPlace))
                                  : juce::File());
    currentPlace = 0;
    for (size_t i = 0; i < places.size(); ++i)
        if (places[i].folder == selected)
            currentPlace = static_cast<int>(i);

    previewButton.setToggleState(settings->getBoolValue(keyPreview, false), juce::dontSendNotification);
}

void BrowserPanel::saveSettings()
{
    if (settings == nullptr)
        return;

    // Other parts of the app may share this settings file: pick up their latest values first so
    // saving doesn't overwrite them with stale copies.
    settings->reload();

    juce::StringArray userPlaces;
    for (const auto& p : places)
        if (p.userAdded)
            userPlaces.add(p.folder.getFullPathName());

    settings->setValue(keyUserPlaces, userPlaces.joinIntoString("\n"));
    settings->setValue(keySelectedPlace, currentFolder().getFullPathName());
    settings->setValue(keyPreview, previewButton.getToggleState());
    settings->saveIfNeeded();
}

//==============================================================================================
// Contents & search
void BrowserPanel::refreshContents()
{
    search.cancel();
    searchDebounceTicks = 0;
    selectedFile = juce::File();
    previewStrip.setFile({});
    if (engine.isPreviewing())
        engine.stopPreview();

    if (isSearchMode())
    {
        startSearch();
    }
    else
    {
        const auto folder = currentFolder();
        tree.showFolder(folder);
        tree.setEmptyText(folder.isDirectory() ? "No audio files or folders here" : "Folder not found");
    }

    resized(); // status line appears/disappears with search mode
    repaint();
}

void BrowserPanel::startSearch()
{
    tree.showSearchResults(currentFolder());
    tree.setEmptyText("Searching" + ellipsis());
    search.start(currentFolder(), searchBox.getText().trim(), engine.getFormatManager().getWildcardForAllFormats(),
                 maxSearchResults);
}

juce::String BrowserPanel::searchStatusText() const
{
    const auto n = tree.getNumSearchResults();
    if (search.isSearching())
        return "Searching" + ellipsis() + "  " + juce::String(n) + (n == 1 ? " result" : " results");
    if (search.reachedLimit())
        return "Showing the first " + juce::String(n) + " results";
    return juce::String(n) + (n == 1 ? " result" : " results");
}

void BrowserPanel::timerCallback()
{
    // Debounced start of a search after typing.
    if (searchDebounceTicks > 0 && --searchDebounceTicks == 0)
        refreshContents();

    if (!isSearchMode())
        return;

    // Collect hits found by the background search since the last tick.
    juce::Array<juce::File> hits;
    const bool wasSearching = search.isSearching();
    if (search.takeNewResults(hits))
        tree.addSearchResults(hits);

    if (!wasSearching && tree.getNumSearchResults() == 0)
        tree.setEmptyText("No results in " + currentFolder().getFileName());

    // Keep the status line live.
    if (auto status = searchStatusText(); status != lastStatusText)
    {
        lastStatusText = status;
        repaint(tree.getX(), tree.getBottom(), tree.getWidth(), statusLineHeight);
    }
}

//==============================================================================================
// Selection & preview
void BrowserPanel::selectionChanged(const juce::File& f)
{
    selectedFile = f;
    previewStrip.setFile(tree.isAudioFile(f) ? f : juce::File());
    updatePreview();
}

void BrowserPanel::updatePreview()
{
    if (previewButton.getToggleState() && tree.isAudioFile(selectedFile))
        engine.previewFile(selectedFile);
    else if (engine.isPreviewing())
        engine.stopPreview();
}

} // namespace gedit::ui
