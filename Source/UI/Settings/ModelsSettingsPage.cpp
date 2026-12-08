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

#include "UI/Settings/ModelsSettingsPage.h"

#include "AI/ProviderSelector.h"
#include "AI/Runtime.h"
#include "AI/Separation/ModelCatalogue.h"
#include "IO/AccelerationCache.h"
#include "IO/AppSettings.h"
#include "IO/ModelStore.h"
#include "UI/Stems/ModelText.h"
#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr int introHeight = 34;
constexpr int folderHeight = 46;
constexpr int diskHeight = 78;
constexpr int footerHeight = 28;
constexpr int errorHeight = 20;
constexpr int sectionGap = 14;
constexpr int rowPadding = 14;
constexpr int confirmButtonWidth = 72;

const char* const intro = "Stem separation models are downloaded the first time you need them. Delete them "
                          "to free up space; they download again when needed.";

const char* const accelerationHint = "Automatic tests each model on this Mac's GPU the first time it's used and "
                                     "keeps whichever engine is fastest and accurate. CPU only never uses the GPU.";

constexpr int automaticItemId = 1;
constexpr int cpuOnlyItemId = 2;

void styleDanger(juce::TextButton& button, bool filled)
{
    button.setColour(juce::TextButton::buttonColourId, filled ? theme::danger : theme::control);
    button.setColour(juce::TextButton::textColourOffId, filled ? theme::textOnAccent : theme::danger);
}

void paintCard(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(theme::card);
    g.fillRoundedRectangle(area.toFloat(), theme::cardRadius);
    g.setColour(theme::cardOutline);
    g.drawRoundedRectangle(area.toFloat().reduced(0.5f), theme::cardRadius, 1.0f);
}

juce::String getStatusText(bool installed, bool partial, float downloadProgress)
{
    if (downloadProgress >= 0.0f)
        return juce::String(juce::roundToInt(downloadProgress * 100.0f)) + "%";
    if (installed)
        return "Installed";
    return partial ? "Partial" : "Not installed";
}
} // namespace

// --- link button ----------------------------------------------------------------------------------
/** Accent text that underlines on hover, for actions that move elsewhere ("Open setup wizard"). */
class ModelsSettingsPage::LinkButton : public juce::Button
{
public:
    explicit LinkButton(const juce::String& text) : juce::Button(text)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus(false);
    }

    void paintButton(juce::Graphics& g, bool isHighlighted, bool isDown) override
    {
        const auto font = theme::font(theme::settingsTextHeight, true);
        g.setColour(isDown ? theme::accent.darker(0.2f) : theme::accent);
        g.setFont(font);
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centredLeft, false);
        if (isHighlighted)
        {
            const auto width = juce::GlyphArrangement::getStringWidth(font, getButtonText());
            g.fillRect(juce::Rectangle<float>(0.0f, getHeight() * 0.5f + font.getHeight() * 0.5f, width, 1.0f));
        }
    }
};

// --- row ------------------------------------------------------------------------------------------
/** One model: its name, the qualities that use it, its status and size, and Download or Delete (with
    an inline confirmation). */
class ModelsSettingsPage::Row : public juce::Component
{
public:
    Row(ModelsSettingsPage& owner, Entry modelEntry, float download)
        : page(owner),
          entry(std::move(modelEntry)),
          downloadProgress(download)
    {
        const auto installed = entry.status != Status::notInstalled;
        const auto& name = entry.info.displayName;
        const auto size = formatByteSize(entry.sizeOnDisk);

        if (installed || !entry.inCatalogue)
        {
            action.setButtonText("Delete");
            action.setTooltip("Delete " + name + " from this Mac (frees " + size + ")");
            styleDanger(action, false);
            action.onClick = [this] { setConfirming(true); };
        }
        else
        {
            action.setButtonText("Download");
            action.setTooltip("Download " + name +
                              (entry.info.sizeBytes > 0 ? " (" + formatByteSize(entry.info.sizeBytes) + ")" : ""));
            action.onClick = [this]
            {
                if (page.onDownloadRequested)
                    page.onDownloadRequested(entry.info);
            };
        }
        if (entry.status == Status::partial && entry.inCatalogue)
        {
            // A partial download can be resumed or thrown away; Delete is the one that frees space.
            action.setButtonText("Delete");
            action.setTooltip("Delete the partial download of " + name + " (frees " + size + ")");
            styleDanger(action, false);
            action.onClick = [this] { setConfirming(true); };
        }
        action.setEnabled(downloadProgress < 0.0f);

        retest.setTooltip("Forget which engine runs " + name + " and test it again the next time it's used");
        retest.onClick = [this] { page.retestModel(entry.info); };

        cancel.setTooltip("Keep " + name);
        cancel.onClick = [this] { setConfirming(false); };
        confirm.setTooltip("Delete " + name + " now");
        styleDanger(confirm, true);
        confirm.onClick = [this] { page.deleteModel(entry.info.fileName); };

        for (auto* button : {&action, &retest, &cancel, &confirm})
        {
            button->setWantsKeyboardFocus(false);
            addChildComponent(*button);
        }
        setConfirming(false);
    }

    void setConfirming(bool shouldConfirm)
    {
        confirming = shouldConfirm;
        action.setVisible(!confirming);
        retest.setVisible(!confirming && entry.canRetest);
        cancel.setVisible(confirming);
        confirm.setVisible(confirming);
        repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(rowPadding, 0);
        const auto buttonArea = [&area](int width)
        { return area.removeFromRight(width).withSizeKeepingCentre(width, theme::modelsButtonHeight); };
        action.setBounds(buttonArea(theme::modelsButtonWidth));
        area.removeFromRight(8);
        retest.setBounds(buttonArea(theme::modelsRetestWidth));
        area = getLocalBounds().reduced(rowPadding, 0);
        confirm.setBounds(buttonArea(confirmButtonWidth));
        area.removeFromRight(8);
        cancel.setBounds(buttonArea(confirmButtonWidth));
    }

    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(rowPadding, 0).toFloat();
        const auto& name = entry.info.displayName;

        if (confirming)
        {
            g.setColour(theme::dangerFaint);
            g.fillRect(getLocalBounds().reduced(1, 1));
            area.removeFromRight(static_cast<float>(2 * confirmButtonWidth + 8 + 10));
            g.setColour(theme::text);
            g.setFont(theme::font(theme::settingsTextHeight, true));
            g.drawText("Delete " + name + "?", area.removeFromTop(area.getHeight() * 0.5f).withTrimmedBottom(1.0f),
                       juce::Justification::bottomLeft, true);
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::settingsHintHeight));
            g.drawText("Frees " + formatByteSize(entry.sizeOnDisk) +
                           (entry.inCatalogue ? ". It downloads again when it's needed." : ". This can't be undone."),
                       area.withTrimmedTop(2.0f), juce::Justification::topLeft, true);
            return;
        }

        // Colour dot (the model's share of the disk bar), name and what uses it.
        const auto installed = entry.status == Status::installed;
        const auto dot = area.removeFromLeft(8.0f).withSizeKeepingCentre(8.0f, 8.0f);
        if (entry.sizeOnDisk > 0)
        {
            g.setColour(entry.colour);
            g.fillEllipse(dot);
        }
        else
        {
            g.setColour(theme::stepTodo);
            g.drawEllipse(dot.reduced(0.5f), 1.0f);
        }
        area.removeFromLeft(12.0f);

        area.removeFromRight(static_cast<float>(theme::modelsButtonWidth + 12));
        if (entry.canRetest)
            area.removeFromRight(static_cast<float>(theme::modelsRetestWidth + 8));
        const auto sizeArea = area.removeFromRight(62.0f);
        area.removeFromRight(10.0f);
        const auto pillArea = area.removeFromRight(static_cast<float>(theme::modelsStatusWidth));
        area.removeFromRight(10.0f);

        auto text = area.withSizeKeepingCentre(area.getWidth(), 34.0f);
        g.setColour(theme::text);
        g.setFont(theme::font(theme::settingsTextHeight, true));
        g.drawText(name, text.removeFromTop(18.0f), juce::Justification::centredLeft, true);
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::settingsHintHeight));
        const auto separator = juce::String(juce::CharPointer_UTF8("  \xc2\xb7  "));
        auto detail = (entry.inCatalogue ? entry.usedBy : juce::String("Not used by GEdit Studio")) + separator +
                      entry.info.fileName;
        if (entry.engine.isNotEmpty())
            detail << separator << entry.engine;
        g.drawText(detail, text, juce::Justification::centredLeft, true);

        // Status pill.
        const auto status = getStatusText(installed, entry.status == Status::partial, downloadProgress);
        const auto colour = downloadProgress >= 0.0f || entry.status == Status::partial
                                ? theme::accent
                                : (installed ? theme::success : theme::textDim);
        const auto pillFont = theme::font(theme::settingsHintHeight, true);
        const auto pillWidth = juce::GlyphArrangement::getStringWidth(pillFont, status) + 18.0f;
        const auto pill = pillArea.withSizeKeepingCentre(pillWidth, 20.0f).withX(pillArea.getRight() - pillWidth);
        g.setColour(colour.withAlpha(0.13f));
        g.fillRoundedRectangle(pill, pill.getHeight() * 0.5f);
        g.setColour(colour);
        g.setFont(pillFont);
        g.drawText(status, pill, juce::Justification::centred, false);

        // Size on disk (or the download size, dimmed, when it isn't here).
        const auto onDisk = entry.sizeOnDisk > 0;
        g.setColour(onDisk ? theme::text : theme::textDim);
        g.setFont(theme::font(theme::settingsTextHeight));
        g.drawText(onDisk ? formatByteSize(entry.sizeOnDisk)
                          : (entry.info.sizeBytes > 0 ? formatByteSize(entry.info.sizeBytes) : juce::String("-")),
                   sizeArea, juce::Justification::centredRight, false);
    }

private:
    ModelsSettingsPage& page;
    const Entry entry;
    const float downloadProgress;
    bool confirming = false;
    juce::TextButton action, retest{"Re-test"}, cancel{"Cancel"}, confirm{"Delete"};
};

// --- page -----------------------------------------------------------------------------------------
ModelsSettingsPage::ModelsSettingsPage(const juce::File& folder)
    : SettingsPage({pageId, "Models", "layers"}),
      store(std::make_unique<io::ModelStore>(folder)),
      accelerationCache(std::make_unique<io::AccelerationCache>()),
      gpuAvailable(ai::isGpuAccelerationAvailable()),
      wizardLink(std::make_unique<LinkButton>("Open setup wizard"))
{
    accelerationLabel.setFont(theme::font(theme::settingsTextHeight));
    accelerationLabel.setColour(juce::Label::textColourId, theme::text);
    accelerationLabel.attachToComponent(&acceleration, true);
    addChildComponent(accelerationLabel);

    acceleration.addItem("Automatic (GPU)", automaticItemId);
    acceleration.addItem("CPU only", cpuOnlyItemId);
    acceleration.setTooltip("Automatic runs each model on this Mac's GPU when a one-time test finds it faster "
                            "and accurate; CPU only always uses the CPU");
    acceleration.onChange = [this]
    {
        if (settings == nullptr || acceleration.getSelectedId() == 0)
            return;
        ai::AccelerationSettings::set(*settings, acceleration.getSelectedId() == cpuOnlyItemId
                                                     ? ai::AccelerationMode::cpuOnly
                                                     : ai::AccelerationMode::automatic);
        refresh();
    };
    acceleration.setWantsKeyboardFocus(false);
    addChildComponent(acceleration);

    revealButton.setTooltip("Show the models folder in Finder");
    revealButton.onClick = [this]
    {
        const auto& folderToShow = store->getFolder();
        if (folderToShow.isDirectory())
            folderToShow.startAsProcess();
        else
            folderToShow.getParentDirectory().startAsProcess();
    };

    wizardLink->setTooltip("Set up stem separation again: pick a quality and download its models");
    wizardLink->onClick = [this]
    {
        if (onOpenWizard)
            onOpenWizard();
    };

    deleteAllButton.setTooltip("Delete every model in the folder (asks first)");
    styleDanger(deleteAllButton, false);
    deleteAllButton.onClick = [this] { setConfirmingDeleteAll(true); };
    cancelAllButton.setTooltip("Keep the models");
    cancelAllButton.onClick = [this] { setConfirmingDeleteAll(false); };
    confirmAllButton.setTooltip("Delete every model now");
    styleDanger(confirmAllButton, true);
    confirmAllButton.onClick = [this] { deleteAll(); };

    for (juce::Component* c : std::initializer_list<juce::Component*>{&revealButton, wizardLink.get(), &deleteAllButton,
                                                                      &cancelAllButton, &confirmAllButton})
    {
        c->setWantsKeyboardFocus(false);
        addAndMakeVisible(*c);
    }
    setConfirmingDeleteAll(false);
    refresh();
}

ModelsSettingsPage::~ModelsSettingsPage() = default;

void ModelsSettingsPage::setCatalogue(ai::StemQuality quality, std::vector<ai::ModelInfo> models)
{
    catalogue[quality == ai::StemQuality::ultra ? 1 : 0] = std::move(models);
    refresh();
}

void ModelsSettingsPage::setFolder(const juce::File& folder)
{
    store = std::make_unique<io::ModelStore>(folder);
    refresh();
}

void ModelsSettingsPage::setSettings(io::AppSettings* newSettings)
{
    settings = newSettings;
    loadAcceleration();
    refresh();
}

bool ModelsSettingsPage::isAccelerationShown() const noexcept { return settings != nullptr && gpuAvailable; }

void ModelsSettingsPage::loadAcceleration()
{
    const auto shown = isAccelerationShown();
    acceleration.setVisible(shown);
    accelerationLabel.setVisible(shown);
    if (shown)
        acceleration.setSelectedId(ai::AccelerationSettings::get(*settings) == ai::AccelerationMode::cpuOnly
                                       ? cpuOnlyItemId
                                       : automaticItemId,
                                   juce::dontSendNotification);
    contentHeightChanged();
    resized();
}

void ModelsSettingsPage::retestModel(const ai::ModelInfo& model)
{
    const auto result = ai::ProviderSelector::forget(model, *accelerationCache);
    errorText = result.failed() ? result.getErrorMessage() : juce::String();
    // Refreshing rebuilds the rows, including the one whose button called this: do it after the click.
    juce::Component::SafePointer<ModelsSettingsPage> safe(this);
    juce::MessageManager::callAsync(
        [safe]
        {
            if (safe != nullptr)
                safe->refresh();
        });
}

void ModelsSettingsPage::setDownloadProgress(const juce::String& fileName, float progress)
{
    if (progress < 0.0f)
        downloads.erase(fileName);
    else
        downloads[fileName] = juce::jlimit(0.0f, 1.0f, progress);
    rebuildRows();
}

void ModelsSettingsPage::pageShown()
{
    loadAcceleration();
    refresh();
}

void ModelsSettingsPage::refresh()
{
    static const std::array<juce::Colour, 5> palette{theme::stemVocals, theme::stemDrums, theme::stemBass,
                                                     theme::stemOther, theme::accent};
    entries.clear();

    auto add = [this](const ai::ModelInfo& info, const juce::String& usedBy, bool inCatalogue)
    {
        for (auto& entry : entries)
            if (entry.info.fileName == info.fileName)
            {
                if (usedBy.isNotEmpty() && !entry.usedBy.contains(usedBy))
                    entry.usedBy << ", " << usedBy;
                return;
            }
        Entry entry;
        entry.info = info;
        entry.usedBy = usedBy;
        entry.inCatalogue = inCatalogue;
        entries.push_back(std::move(entry));
    };

    for (const auto quality : {ai::StemQuality::ultra, ai::StemQuality::fast})
        for (const auto& info : catalogue[quality == ai::StemQuality::ultra ? 1 : 0])
            add(info, getQualityName(quality), true);

    for (const auto& fileName : store->getModelFileNames())
    {
        ai::ModelInfo info;
        info.id = fileName;
        info.displayName = fileName;
        info.fileName = fileName;
        add(info, {}, false);
    }

    size_t colourIndex = 0;
    for (auto& entry : entries)
    {
        const auto& fileName = entry.info.fileName;
        // A catalogue model of the wrong size is an unfinished copy: it counts as partial.
        const auto installed =
            entry.inCatalogue ? ai::ModelCatalogue::isInstalled(entry.info, *store) : store->contains(fileName);
        if (installed)
            entry.status = Status::installed;
        else if (store->hasPartialDownload(fileName) || store->contains(fileName))
            entry.status = Status::partial;
        else
            entry.status = Status::notInstalled;
        entry.sizeOnDisk = store->getSizeOnDisk(fileName);
        entry.colour = palette[colourIndex % palette.size()];

        // The engine each installed catalogue model runs on, where there is a choice.
        if (isAccelerationShown() && entry.inCatalogue && entry.status == Status::installed)
        {
            if (ai::AccelerationSettings::get(*settings) == ai::AccelerationMode::cpuOnly)
            {
                entry.engine = "CPU";
            }
            else if (const auto decision = ai::ProviderSelector::getStoredDecision(
                         ai::ProviderSelector::getCacheKey(entry.info), ai::Runtime::getVersion(), *accelerationCache))
            {
                entry.engine = ai::getEngineName(decision->provider);
                entry.canRetest = true;
            }
            else
            {
                entry.engine = "Engine chosen on first use";
            }
        }
        if (entry.sizeOnDisk > 0)
            ++colourIndex;
    }

    totalSize = store->getTotalSize();
    freeSpace = store->getFreeSpace();
    setConfirmingDeleteAll(false);
    rebuildRows();
}

void ModelsSettingsPage::rebuildRows()
{
    rows.clear();
    for (const auto& entry : entries)
    {
        const auto found = downloads.find(entry.info.fileName);
        auto row = std::make_unique<Row>(*this, entry, found != downloads.end() ? found->second : -1.0f);
        addAndMakeVisible(*row);
        rows.push_back(std::move(row));
    }
    deleteAllButton.setEnabled(totalSize > 0);
    contentHeightChanged();
    resized();
    repaint();
}

void ModelsSettingsPage::showError(const juce::String& message)
{
    errorText = message;
    contentHeightChanged();
    resized();
    repaint();
}

void ModelsSettingsPage::deleteModel(const juce::String& fileName)
{
    const auto result = store->remove(fileName);
    errorText = result.failed() ? result.getErrorMessage() : juce::String();
    // Deleting rebuilds the rows, including the one whose button called this: do it after the click.
    juce::Component::SafePointer<ModelsSettingsPage> safe(this);
    juce::MessageManager::callAsync(
        [safe]
        {
            if (safe == nullptr)
                return;
            safe->refresh();
            if (safe->onModelsChanged)
                safe->onModelsChanged();
        });
}

void ModelsSettingsPage::deleteAll()
{
    juce::String failures;
    for (const auto& fileName : store->getModelFileNames())
        if (const auto result = store->remove(fileName); result.failed())
            failures = result.getErrorMessage();
    errorText = failures;
    refresh();
    if (onModelsChanged)
        onModelsChanged();
}

void ModelsSettingsPage::setConfirmingDeleteAll(bool confirming)
{
    confirmingDeleteAll = confirming;
    deleteAllButton.setVisible(!confirming);
    cancelAllButton.setVisible(confirming);
    confirmAllButton.setVisible(confirming);
    repaint();
}

juce::int64 ModelsSettingsPage::getCatalogueSize() const
{
    juce::int64 total = 0;
    for (const auto& entry : entries)
        if (entry.inCatalogue)
            total += entry.info.sizeBytes;
    return total;
}

int ModelsSettingsPage::getContentHeight(int /*width*/) const
{
    const auto numRows = juce::jmax(1, static_cast<int>(rows.size()));
    const auto accelerationHeight =
        isAccelerationShown() ? theme::settingsRowHeight + theme::modelsAccelerationHintHeight + sectionGap : 0;
    return introHeight + sectionGap + accelerationHeight + folderHeight + sectionGap + diskHeight + sectionGap +
           numRows * theme::modelsRowHeight + sectionGap + footerHeight + (errorText.isNotEmpty() ? errorHeight : 0) +
           theme::settingsPadding;
}

void ModelsSettingsPage::resized()
{
    auto area = getLocalBounds();
    introArea = area.removeFromTop(introHeight);
    area.removeFromTop(sectionGap);

    accelerationHintArea = {};
    if (isAccelerationShown())
    {
        auto row = area.removeFromTop(theme::settingsRowHeight);
        row.removeFromLeft(theme::settingsLabelWidth); // the attached label sits here
        acceleration.setBounds(row.removeFromLeft(theme::settingsControlWidth));
        accelerationHintArea = area.removeFromTop(theme::modelsAccelerationHintHeight);
        area.removeFromTop(sectionGap);
    }

    folderArea = area.removeFromTop(folderHeight);
    revealButton.setBounds(folderArea.withLeft(folderArea.getRight() - 128).withSizeKeepingCentre(128, 26));
    area.removeFromTop(sectionGap);

    diskArea = area.removeFromTop(diskHeight);
    area.removeFromTop(sectionGap);

    listArea = area.removeFromTop(juce::jmax(1, static_cast<int>(rows.size())) * theme::modelsRowHeight);
    auto rowArea = listArea;
    for (auto& row : rows)
        row->setBounds(rowArea.removeFromTop(theme::modelsRowHeight));
    area.removeFromTop(sectionGap);

    footerArea = area.removeFromTop(footerHeight);
    auto footer = footerArea;
    wizardLink->setBounds(footer.removeFromLeft(150));
    const auto right = footer;
    deleteAllButton.setBounds(right.withLeft(right.getRight() - 136));
    auto confirmRow = right;
    confirmAllButton.setBounds(confirmRow.removeFromRight(96));
    confirmRow.removeFromRight(8);
    cancelAllButton.setBounds(confirmRow.removeFromRight(confirmButtonWidth));

    errorArea = errorText.isNotEmpty() ? area.removeFromTop(errorHeight) : juce::Rectangle<int>();
}

void ModelsSettingsPage::paint(juce::Graphics& g)
{
    drawHint(g, intro, introArea);
    if (!accelerationHintArea.isEmpty())
        drawHint(g, accelerationHint, accelerationHintArea);

    // Folder.
    {
        auto area = folderArea.withTrimmedRight(140);
        g.setColour(theme::text);
        g.setFont(theme::font(theme::settingsTextHeight, true));
        g.drawText("Models folder", area.removeFromTop(20), juce::Justification::centredLeft, false);
        g.setColour(theme::textDim);
        g.setFont(theme::monoFont(11.5f));
        const auto path = store->getFolder().getFullPathName().replace(
            juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName(), "~");
        g.drawFittedText(path, area.removeFromTop(20), juce::Justification::centredLeft, 1, 0.9f);
    }

    // Disk used: a bar split by model, out of everything the catalogue would take.
    {
        paintCard(g, diskArea);
        auto area = diskArea.reduced(16, 14);
        auto top = area.removeFromTop(22);
        g.setColour(theme::text);
        g.setFont(theme::font(theme::settingsTextHeight, true));
        g.drawText("Disk used", top, juce::Justification::centredLeft, false);
        g.setFont(theme::font(17.0f, true));
        g.drawText(formatByteSize(totalSize), top, juce::Justification::centredRight, false);

        area.removeFromTop(8);
        const auto bar = area.removeFromTop(theme::modelsDiskBarHeight).toFloat();
        const auto full = static_cast<double>(juce::jmax(totalSize, getCatalogueSize(), juce::int64{1}));
        const auto radius = bar.getHeight() * 0.5f;
        g.setColour(theme::progressTrack);
        g.fillRoundedRectangle(bar, radius);

        juce::Graphics::ScopedSaveState clip(g);
        juce::Path rounded;
        rounded.addRoundedRectangle(bar, radius);
        g.reduceClipRegion(rounded);
        auto x = bar.getX();
        for (const auto& entry : entries)
        {
            if (entry.sizeOnDisk <= 0)
                continue;
            const auto width = static_cast<float>(static_cast<double>(entry.sizeOnDisk) / full * bar.getWidth());
            g.setColour(entry.colour);
            g.fillRect(juce::Rectangle<float>(x, bar.getY(), juce::jmax(2.0f, width), bar.getHeight()));
            x += width;
            g.setColour(theme::card);
            g.fillRect(juce::Rectangle<float>(x - 1.0f, bar.getY(), 1.0f, bar.getHeight())); // separator
        }

        area.removeFromTop(8);
        juce::String detail;
        if (const auto catalogueSize = getCatalogueSize(); catalogueSize > 0)
            detail << formatByteSize(catalogueSize) << " with every model installed";
        if (freeSpace > 0)
            detail << (detail.isNotEmpty() ? "  \xc2\xb7  " : "") << formatByteSize(freeSpace) << " free on this disk";
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::settingsHintHeight));
        g.drawText(detail, area, juce::Justification::centredLeft, true);
    }

    // The list's card, behind the rows; dividers between them.
    paintCard(g, listArea);
    if (rows.empty())
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::settingsTextHeight));
        g.drawText("No models yet. Open the setup wizard to download some.", listArea.reduced(rowPadding, 0),
                   juce::Justification::centredLeft, true);
    }
    g.setColour(theme::cardDivider);
    for (size_t i = 1; i < rows.size(); ++i)
        g.fillRect(listArea.getX() + rowPadding, rows[i]->getY(), listArea.getWidth() - 2 * rowPadding, 1);

    if (confirmingDeleteAll)
    {
        g.setColour(theme::text);
        g.setFont(theme::font(theme::settingsTextHeight, true));
        g.drawText("Delete all models (" + formatByteSize(totalSize) + ")?",
                   footerArea.withTrimmedLeft(160).withTrimmedRight(2 * confirmButtonWidth + 40),
                   juce::Justification::centredRight, true);
    }

    if (errorText.isNotEmpty())
    {
        g.setColour(theme::danger);
        g.setFont(theme::font(theme::settingsHintHeight));
        g.drawText(errorText, errorArea, juce::Justification::centredLeft, true);
    }
}

} // namespace gedit::ui
