#pragma once

#include "BrowserTree.h"
#include "BrowserWidgets.h"
#include "FileSearch.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>
#include <memory>
#include <vector>

namespace gedit
{

class AudioEngine;

/** Left sidebar file browser, in the spirit of Ableton's browser.

    Layout: a header with the search field and the preview (headphones) toggle; below it a narrow
    "Places" column (Music, Downloads, Desktop, Home and user-added folders) next to a compact tree
    of the selected place's folders and audio files; a thin waveform strip of the selected file at
    the bottom.

    - Typing in the search field searches the current place recursively on a background thread
      (first 2,000 hits), listing results as they arrive.
    - With preview on, selecting an audio file auditions it through AudioEngine::previewFile.
    - Double-click / Enter on an audio file calls onFileChosen; dragging one out starts a JUCE drag
      with description "file:<absolute path>" (the parent must be a DragAndDropContainer).
    - User places, the selected place and the preview toggle persist in "GEdit Studio.settings". */
class BrowserPanel : public juce::Component, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit BrowserPanel(AudioEngine&);
    ~BrowserPanel() override;

    /** Double-click / Enter on an audio file. */
    std::function<void(const juce::File&)> onFileChosen;

    /** Move keyboard focus to the search field and select its text (Cmd+F). */
    void focusSearch();

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    struct Place
    {
        juce::String name;
        juce::File folder;
        bool userAdded = false;
    };

    // ListBoxModel (Places column).
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void selectedRowsChanged(int lastRowSelected) override;
    void returnKeyPressed(int lastRowSelected) override;
    juce::String getTooltipForRow(int row) override;

    void timerCallback() override;

    void loadSettings();
    void saveSettings();

    void selectPlace(int index);
    void showPlaceMenu(int row);
    void addFolder();
    void removePlace(int index);
    int addFolderRow() const { return static_cast<int>(places.size()); }

    /** Re-list the tree for the current place and search text. */
    void refreshContents();
    void startSearch();
    bool isSearchMode() const { return searchBox.getText().trim().isNotEmpty(); }
    juce::File currentFolder() const;

    void selectionChanged(const juce::File&);
    void updatePreview();
    juce::String searchStatusText() const;

    AudioEngine& engine;

    juce::TextEditor searchBox;
    browser::PreviewButton previewButton;
    juce::ListBox placesList;
    browser::BrowserTree tree;
    browser::PreviewStrip previewStrip;
    browser::FileSearch search;

    std::unique_ptr<juce::PropertiesFile> settings;
    std::vector<Place> places;
    int currentPlace = 0;
    juce::File selectedFile;
    std::unique_ptr<juce::FileChooser> chooser;

    int searchDebounceTicks = 0; // timer ticks left before a typed query starts searching
    juce::String lastStatusText;

    class SearchKeyListener;
    std::unique_ptr<SearchKeyListener> searchKeys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BrowserPanel)
};

} // namespace gedit
