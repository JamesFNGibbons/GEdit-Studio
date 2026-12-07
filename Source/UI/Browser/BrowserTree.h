#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace gedit::browser
{

/** The browser's right-hand column: a compact tree of folders and audio files.

    It shows either the contents of one folder (folders expand lazily when opened) or a flat list
    of search results. Rows are ~18 px, styled from the Theme. Audio files can be dragged out
    (description "file:<absolute path>"), double-clicked or chosen with Enter. */
class BrowserTree : public juce::TreeView
{
public:
    static constexpr int rowHeight = 18;

    BrowserTree();
    ~BrowserTree() override;

    /** Which files count as audio (from the format manager's wildcard, e.g. "*.wav;*.mp3"). */
    void setAudioWildcard(const juce::String& wildcard);
    bool isAudioFile(const juce::File&) const;

    /** Show the folders and audio files inside `folder`. */
    void showFolder(const juce::File& folder);
    /** Switch to an (initially empty) flat list of search results under `searchRoot`. */
    void showSearchResults(const juce::File& searchRoot);
    /** Append files to the search result list started with showSearchResults(). */
    void addSearchResults(const juce::Array<juce::File>& files);
    int getNumSearchResults() const;

    /** Message drawn in the middle when the tree is empty ("No results", ...). */
    void setEmptyText(const juce::String& text);

    /** Select the first row (used when moving focus from the search field into the tree). */
    void selectFirstRow();

    /** The selected file or folder; a default File when nothing is selected. */
    juce::File getSelectedFile() const;

    /** Called when the selected row changes (file or folder). */
    std::function<void(const juce::File&)> onSelectionChanged;
    /** Called on double-click / Enter on an audio file. */
    std::function<void(const juce::File&)> onFileChosen;

    // Called by the items.
    void itemSelected(const juce::File&);
    void itemChosen(const juce::File&);

    bool keyPressed(const juce::KeyPress&) override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void focusGained(FocusChangeType) override { updateSelectionColour(); }
    void focusLost(FocusChangeType) override { updateSelectionColour(); }
    void focusOfChildComponentChanged(FocusChangeType) override { updateSelectionColour(); }

private:
    class RootItem;
    class FileItem;

    void setRoot(std::unique_ptr<juce::TreeViewItem>);
    /** Selected rows read brighter while the tree has keyboard focus, Ableton-style. */
    void updateSelectionColour();

    std::unique_ptr<juce::TreeViewItem> root;
    std::unique_ptr<juce::WildcardFileFilter> audioFilter;
    juce::File searchRoot; // valid while showing search results
    juce::String emptyText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BrowserTree)
};

} // namespace gedit::browser
