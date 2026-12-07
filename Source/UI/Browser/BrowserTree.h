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

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace gedit::ui::browser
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

} // namespace gedit::ui::browser
