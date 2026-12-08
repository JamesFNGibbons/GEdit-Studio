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

#pragma once

#include "AI/Stems.h"
#include "UI/Settings/SettingsPage.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace gedit::io
{
class AccelerationCache;
class AppSettings;
class ModelStore;
} // namespace gedit::io

namespace gedit::ui
{

/** Settings > Models: the neural-network models on this Mac and the disk space they use.

    Shows the models folder (with Reveal in Finder), a bar of the space used, and a row per model:
    every model of the catalogue (given per quality with setCatalogue(), so each row says which
    quality uses it) plus any other model file found in the folder. Each row shows its size on disk
    and whether it's installed, not installed or a partial download, with Download or Delete. Deleting
    (one model, or all of them) asks for confirmation inside the page, not in a modal alert, and goes
    through io::ModelStore::remove(). "Open setup wizard" hands over to the Stems setup wizard.

    The page runs no downloads: Download calls onDownloadRequested, and the app reports progress with
    setDownloadProgress() and calls refresh() when the download ends.

    Acceleration (only where ai::isGpuAccelerationAvailable(), and once setSettings() has been
    called; elsewhere none of it is shown): an "Acceleration" row choosing Automatic (GPU) or CPU only
    (ai::AccelerationSettings), and on each installed catalogue model's row the engine it runs on
    ("GPU (WebGPU)", "GPU (Core ML)" or "CPU", from ai::ProviderSelector's stored decision) with
    "Re-test", which forgets the decision so the next separation benchmarks the model again. Message
    thread only. */
class ModelsSettingsPage : public SettingsPage
{
public:
    static constexpr const char* pageId = "models";

    /** Shows the models in `folder` (normally io::ModelStore::getDefaultFolder()). */
    explicit ModelsSettingsPage(const juce::File& folder);
    ~ModelsSettingsPage() override;

    /** The models `quality` uses. Rows are listed Ultra first, then Balanced, then Fast, then unknown
        files. */
    void setCatalogue(ai::StemQuality quality, std::vector<ai::ModelInfo> models);

    /** Shows another folder (e.g. a test folder in a snapshot). */
    void setFolder(const juce::File& folder);

    /** The settings the Acceleration row reads and writes; they must outlive the page. Null hides
        the acceleration options. */
    void setSettings(io::AppSettings* settings);

    /** Rescans the folder. Called whenever the page is shown. */
    void refresh();

    /** Progress 0..1 of a download of model `fileName`, or a negative value once it has ended. */
    void setDownloadProgress(const juce::String& fileName, float progress);

    /** Shows `message` in red under the list (e.g. a download that failed); empty hides it. */
    void showError(const juce::String& message);

    /** The user asked to download `model` (a catalogue model that isn't installed). */
    std::function<void(const ai::ModelInfo& model)> onDownloadRequested;
    /** The user pressed "Open setup wizard". */
    std::function<void()> onOpenWizard;
    /** Models were deleted (e.g. so the Stems section can show its setup again). */
    std::function<void()> onModelsChanged;

    int getContentHeight(int width) const override;
    void pageShown() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Row;
    class LinkButton;

    enum class Status
    {
        installed,
        partial,
        notInstalled
    };

    struct Entry
    {
        ai::ModelInfo info;
        juce::String usedBy; // "Ultra", "Ultra, Fast", or empty for a file that isn't in the catalogue
        bool inCatalogue = true;
        Status status = Status::notInstalled;
        juce::int64 sizeOnDisk = 0;
        juce::Colour colour;
        juce::String engine;    // "GPU (WebGPU)", "CPU" ...; empty when acceleration isn't shown
        bool canRetest = false; // a stored decision that "Re-test" can forget
    };

    void rebuildRows();
    void deleteModel(const juce::String& fileName);
    void retestModel(const ai::ModelInfo& model);
    bool isAccelerationShown() const noexcept;
    void loadAcceleration();
    void deleteAll();
    void setConfirmingDeleteAll(bool confirming);
    juce::int64 getCatalogueSize() const;

    std::unique_ptr<io::ModelStore> store;
    std::unique_ptr<io::AccelerationCache> accelerationCache;
    io::AppSettings* settings = nullptr;
    const bool gpuAvailable;
    std::array<std::vector<ai::ModelInfo>, 3> catalogue; // indexed by ai::getStemQualityIndex()
    std::vector<Entry> entries;
    std::vector<std::unique_ptr<Row>> rows;
    std::map<juce::String, float> downloads; // fileName -> progress
    juce::int64 totalSize = 0, freeSpace = 0;
    juce::String errorText;
    bool confirmingDeleteAll = false;

    juce::TextButton revealButton{"Reveal in Finder"};
    std::unique_ptr<LinkButton> wizardLink;
    juce::TextButton deleteAllButton{"Delete all models"}, cancelAllButton{"Cancel"}, confirmAllButton{"Delete all"};

    juce::Label accelerationLabel{{}, "Acceleration"};
    juce::ComboBox acceleration;

    juce::Rectangle<int> introArea, accelerationHintArea, folderArea, diskArea, listArea, footerArea, errorArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModelsSettingsPage)
};

} // namespace gedit::ui
