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

#include "MainComponent.h"

#include "AI/ProviderSelector.h"
#include "AI/Separation/ModelCatalogue.h"
#include "Core/TimeFormat.h"
#include "Engine/ModelInstallJob.h"
#include "Engine/StemPreview.h"
#include "Engine/StemSeparationJob.h"
#include "IO/ModelStore.h"
#include "UI/Settings/AudioSettingsPage.h"
#include "UI/Settings/GeneralSettingsPage.h"
#include "UI/Settings/ModelsSettingsPage.h"
#include "UI/Stems/ModelText.h"
#include "UI/Theme.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace gedit::app
{

// =============================================================================================
/** A thin draggable bar between two panels. Reports the drag delta in pixels. */
class MainComponent::Divider : public juce::Component
{
public:
    explicit Divider(bool isVertical) : vertical(isVertical)
    {
        setMouseCursor(vertical ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    }

    std::function<void()> onDragStart;
    std::function<void(int)> onDrag;
    std::function<void()> onDragEnd, onDoubleClick;

    void paint(juce::Graphics& g) override
    {
        g.fillAll(isMouseOverOrDragging() ? ui::theme::controlHover : ui::theme::background);
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override
    {
        if (onDragStart)
            onDragStart();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (onDrag)
            onDrag(vertical ? e.getDistanceFromDragStartX() : e.getDistanceFromDragStartY());
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (onDragEnd)
            onDragEnd();
    }
    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        if (onDoubleClick)
            onDoubleClick();
    }

private:
    bool vertical;
};

// =============================================================================================
/** The Studio section's container. Its panels are MainComponent members; it only hosts them and
    asks for a layout when resized. */
class MainComponent::StudioPanel : public juce::Component
{
public:
    std::function<void()> onResized;
    void resized() override
    {
        if (onResized)
            onResized();
    }
};

juce::Component& MainComponent::getStudioPanelComponent() noexcept { return *studioPanel; }

// =============================================================================================
MainComponent::MainComponent()
{
    setLookAndFeel(&lookAndFeel);
    juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);

    studioPanel = std::make_unique<StudioPanel>();
    studioPanel->onResized = [this] { layoutStudio(); };
    for (auto* c : std::initializer_list<juce::Component*>{&controlBar, &sections, &statusBar})
        addAndMakeVisible(c);
    for (auto* c : std::initializer_list<juce::Component*>{&browser, &arrangement, &detail})
        studioPanel->addAndMakeVisible(c);
    studioPanel->addChildComponent(mixer);
    studioPanel->addChildComponent(devices);
    // Clicking the master strip, a track's "FX" badge or dropping a device on a track header shows the
    // device view (the selection already says which chain).
    mixer.onMasterClicked = [this] { showDevices(); };
    arrangement.onShowDevices = [this] { showDevices(); };

    overviewVisible = settings.getBool(overviewVisibleKey, true);
    overviewHeight = juce::jmax(overviewMinimumHeight, settings.getInt(overviewHeightKey, ui::theme::overviewHeight));
    overview.setVisible(overviewVisible);
    studioPanel->addChildComponent(overview);
    studioPanel->addChildComponent(overviewHeader);
    overviewHeader.onModeChosen = [this](bool follow) { setOverviewFollows(follow); };
    overview.getVisibleRange = [this] { return std::optional<model::BeatRange>(arrangement.getVisibleRange()); };
    // The overview follows the arrangement's zoom and scroll; gestures over it go to the arrangement.
    overview.onWheel = [this](const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
    { arrangement.mouseWheelMove(e.getEventRelativeTo(&arrangement), wheel); };
    overview.onMagnify = [this](const juce::MouseEvent& e, float scale)
    { arrangement.mouseMagnify(e.getEventRelativeTo(&arrangement), scale); };
    arrangement.onViewChanged = [this] { overview.viewChanged(); };
    overview.onScrollRequested = [this](double startBeat)
    {
        // scrollToBeat leaves 5% of the view before the beat; the box wants the view to start there.
        arrangement.scrollToBeat(startBeat + arrangement.getVisibleRange().length() * 0.05);
    };
    overview.setFollowsView(settings.getBool(overviewFollowsKey, true));
    overviewHeader.setFollowsView(overview.getFollowsView());
    overview.onModeRequested = [this](bool follow) { setOverviewFollows(follow); };

    browserDivider = std::make_unique<Divider>(true);
    detailDivider = std::make_unique<Divider>(false);
    overviewDivider = std::make_unique<Divider>(false);
    studioPanel->addAndMakeVisible(*browserDivider);
    studioPanel->addAndMakeVisible(*detailDivider);
    studioPanel->addChildComponent(*overviewDivider);

    // Drag the bar under the overview to resize it; double-click it for the default height.
    overviewDivider->onDragStart = [this] { panelSizeAtDragStart = overviewHeight; };
    overviewDivider->onDrag = [this](int dy)
    {
        overviewHeight = juce::jlimit(overviewMinimumHeight, juce::jmax(overviewMinimumHeight, getHeight() / 3),
                                      panelSizeAtDragStart + dy);
        resized();
    };
    overviewDivider->onDragEnd = [this] { settings.setInt(overviewHeightKey, overviewHeight); };
    overviewDivider->onDoubleClick = [this]
    {
        overviewHeight = ui::theme::overviewHeight;
        settings.setInt(overviewHeightKey, overviewHeight);
        resized();
    };

    browserDivider->onDragStart = [this] { panelSizeAtDragStart = browserWidth; };
    browserDivider->onDrag = [this](int dx)
    {
        browserWidth = juce::jlimit(160, juce::jmax(160, getWidth() / 2), panelSizeAtDragStart + dx);
        resized();
    };
    // The bottom panel showing: the mixer, else the device view, else the clip detail view.
    detailDivider->onDragStart = [this]
    {
        panelSizeAtDragStart = mixerVisible ? mixerHeight : devicesVisible ? devicesHeight : detailHeight;
    };
    detailDivider->onDrag = [this](int dy)
    {
        const auto minimum = mixerVisible     ? ui::MixerView::minimumHeight
                             : devicesVisible ? ui::theme::deviceViewMinimumHeight
                                              : ui::ClipDetailView::minimumHeight;
        (mixerVisible     ? mixerHeight
         : devicesVisible ? devicesHeight
                          : detailHeight) =
            juce::jlimit(minimum, juce::jmax(minimum, getHeight() / 2), panelSizeAtDragStart - dy);
        resized();
    };

    // Sections: Studio is today's whole layout; the rest show placeholders until they're built.
    // The last section shown comes back on the next launch.
    sections.setPanel(ui::Section::studio, *studioPanel);
    sections.setPanel(ui::Section::stems, stemsPanel);
    sections.setPanel(ui::Section::master, masterSection);
    masterSection.onShowDevices = [this]
    {
        editorState.selectMaster();
        showDevices();
    };
    stemsPanel.onSeparate = [this](const ui::StemSeparationRequest& r) { separateStems(r); };
    stemsPanel.onCancel = [this] { cancelStemSeparation(); };
    // The quality is remembered (ultra, the default, until the user picks another). Older versions
    // stored nothing, or a number, which ai::stemQualityFromId() still reads.
    if (const auto saved = ai::stemQualityFromId(settings.getString(stemQualityKey, {})))
        stemsPanel.setQuality(*saved);
    stemsPanel.onQualityChanged = [this](ai::StemQuality quality)
    { settings.setString(stemQualityKey, ai::getStemQualityId(quality)); };
    if (settings.getString(stretchEngineKey, "finer") == "faster")
        engine.setPlaybackStretchEngine(dsp::Stretcher::Engine::faster);
    auto& stemPreviews = stemsPanel.getStemPreviewList();
    stemPreviews.onAudition = [this](size_t stem, juce::int64 startSample) { return auditionStem(stem, startSample); };
    stemPreviews.onStopAudition = [this] { stopStemAudition(); };
    stemPreviews.getAuditionPosition = [this]() -> std::optional<double>
    {
        if (stemAuditionSerial == 0 || !engine.isPreviewing() || engine.getPreviewSerial() != stemAuditionSerial)
            return std::nullopt;
        return engine.getPreviewPosition();
    };
    updateStemsPanel();
    setUpStemMenuActions();

    // The stems setup wizard covers the panel on first run, and whenever Separate is pressed for a
    // quality whose models aren't downloaded.
    for (const auto quality : ai::getStemQualities())
        stemsWizard.setModels(quality, ai::ModelCatalogue::getModelsFor(quality));
    stemsWizard.onInstallRequested = [this](ai::StemQuality quality) { installStemModels(quality); };
    stemsWizard.onCancel = [this]
    {
        if (modelInstallJob != 0)
            jobQueue.cancel(modelInstallJob);
        else
            stemsWizard.setInstallResult(core::Job::cancelledResult());
    };
    stemsWizard.onDismissed = [this]
    {
        pendingSeparation.reset();
        stemsPanel.setOverlay(nullptr);
    };
    stemsWizard.onFinished = [this]
    {
        const auto quality = stemsWizard.getSelectedQuality();
        stemsPanel.setQuality(quality);
        settings.setString(stemQualityKey, ai::getStemQualityId(quality));
        stemsPanel.setOverlay(nullptr);
        // A right-click separation was waiting for these models: start it now.
        if (auto pending = std::exchange(pendingSeparation, std::nullopt); pending && areStemModelsInstalled(quality))
            separateTrack(pending->trackId, quality, std::move(pending->stems));
    };
    const auto qualities = ai::getStemQualities();
    if (std::none_of(qualities.begin(), qualities.end(),
                     [this](ai::StemQuality quality) { return areStemModelsInstalled(quality); }))
        showStemsWizard(ui::StemsSetupWizard::Step::welcome);

    setUpRestore();

    sections.onSectionRequested = [this](ui::Section s) { showSection(s); };
    controlBar.onSectionChosen = [this](ui::Section s) { showSection(s); };
    controlBar.onTempoChangedByUser = [this](double oldBpm, double newBpm) { tempoChangedByUser(oldBpm, newBpm); };
    {
        const auto saved = ui::sectionFromId(settings.getString(sectionKey, {}));
        const auto section = saved.value_or(ui::Section::studio);
        sections.setSection(section);
        controlBar.setSection(section);
    }

    controlBar.onPlay = [this] { play(true); };
    controlBar.onStop = [this] { stop(); };
    browser.onFileChosen = [this](const juce::File& f) { loadFile(f); };
    arrangement.onFilesDropped =
        [this](const juce::Array<juce::File>& files, int index, std::optional<juce::Uuid> intoTrack, double beat)
    { filesDroppedOnArrangement(files, index, intoTrack, beat); };

    edit.addListener(this);
    jobQueue.addListener(this);
    decodeQueue.addListener(this);
    editorState.addChangeListener(this);
    editorState.onSourceBeatsWanted = [this](const juce::Uuid& sourceId) { detectSourceBeats(sourceId); };

    commandManager.registerAllCommandsForTarget(this);
    commandManager.setFirstCommandTarget(this);
    addKeyListener(commandManager.getKeyMappings());
    setApplicationCommandManagerToWatch(&commandManager);

#if JUCE_MAC
    // Settings... goes in the app menu, as on every Mac app.
    juce::PopupMenu appMenu;
    appMenu.addCommandItem(&commandManager, cmdSettings);
    juce::MenuBarModel::setMacMainMenu(this, &appMenu);
#endif

    setAutosaveInterval(ui::GeneralSettingsPage::getAutosaveSeconds(settings));
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<MainComponent>(this)]
        {
            if (safe != nullptr)
                safe->offerRecovery();
        });

    setWantsKeyboardFocus(true);
    setSize(1440, 880);
    updateTitle();
}

MainComponent::~MainComponent()
{
    settingsWindow.reset();             // its pages use the engine and settings, and our look and feel
    delete exportWindow.getComponent(); // it refers to the job queue and settings owned here
    jobQueue.removeListener(this);
    jobQueue.cancelAll();
    decodeQueue.removeListener(this);
    trackLoader.cancelAll();
    stemImporter.cancelAll();
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(nullptr);
#endif
    editorState.removeChangeListener(this);
    editorState.onSourceBeatsWanted = nullptr;
    edit.removeListener(this);
    engine.stop();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

// --- sections -------------------------------------------------------------------------------
void MainComponent::showSection(ui::Section section)
{
    if (section != sections.getSection())
    {
        sections.setSection(section);
        settings.setString(sectionKey, ui::getSectionInfo(section).id);
    }
    controlBar.setSection(section);

    // Keyboard focus may have been inside a panel that's now hidden; keep shortcuts working.
    if (auto* focused = juce::Component::getCurrentlyFocusedComponent(); focused == nullptr || !focused->isShowing())
        grabKeyboardFocus();

    commandManager.commandStatusChanged();
}

bool MainComponent::showStudio()
{
    if (sections.getSection() == ui::Section::studio)
        return false;
    showSection(ui::Section::studio);
    return true;
}

void MainComponent::showDevices()
{
    showStudio();
    if (devicesVisible && !mixerVisible)
        return;
    devicesVisible = true;
    mixerVisible = false;
    resized();
}

// --- layout ---------------------------------------------------------------------------------
void MainComponent::paint(juce::Graphics& g) { g.fillAll(ui::theme::background); }

void MainComponent::setOverviewFollows(bool follow)
{
    overview.setFollowsView(follow);
    overviewHeader.setFollowsView(follow);
    settings.setBool(overviewFollowsKey, follow);
    commandManager.commandStatusChanged();
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    controlBar.setBounds(area.removeFromTop(ui::theme::controlBarHeight));
    statusBar.setBounds(area.removeFromBottom(ui::theme::statusBarHeight));
    sections.setBounds(area);
    // The Studio panel lays itself out when resized, but the view toggles change its layout
    // without changing its size.
    layoutStudio();
}

void MainComponent::layoutStudio()
{
    auto area = studioPanel->getLocalBounds();
    area.reduce(ui::theme::panelGap, ui::theme::panelGap);

    // The browser runs the full height on the left.
    browser.setVisible(browserVisible);
    browserDivider->setVisible(browserVisible);
    if (browserVisible)
    {
        browser.setBounds(area.removeFromLeft(browserWidth));
        browserDivider->setBounds(area.removeFromLeft(ui::theme::panelGap * 2));
    }

    // The overview row tops the arrangement column: the strip over the timeline (placed once the
    // arrangement is laid out, below, so the two line up) and its header over the track headers.
    overview.setVisible(overviewVisible);
    overviewHeader.setVisible(overviewVisible);
    overviewDivider->setVisible(overviewVisible);
    juce::Rectangle<int> overviewRow;
    if (overviewVisible)
    {
        // Keep at least a third of the window for everything below.
        const auto height =
            juce::jlimit(overviewMinimumHeight, juce::jmax(overviewMinimumHeight, getHeight() / 3), overviewHeight);
        overviewRow = area.removeFromTop(height);
        overviewDivider->setBounds(area.removeFromTop(ui::theme::panelGap * 2));
    }

    // The bottom panel: the mixer, the device view or the clip detail view.
    const bool showDeviceView = devicesVisible && !mixerVisible;
    mixer.setVisible(mixerVisible);
    devices.setVisible(showDeviceView);
    detail.setVisible(detailVisible && !mixerVisible && !showDeviceView);
    detailDivider->setVisible(mixerVisible || showDeviceView || detailVisible);
    if (mixerVisible || showDeviceView || detailVisible)
    {
        auto& panel = mixerVisible     ? static_cast<juce::Component&>(mixer)
                      : showDeviceView ? static_cast<juce::Component&>(devices)
                                       : static_cast<juce::Component&>(detail);
        const auto wanted = mixerVisible ? mixerHeight : showDeviceView ? devicesHeight : detailHeight;
        // Never squeeze the arrangement below its minimum.
        const auto height = juce::jmax(
            0, juce::jmin(wanted, area.getHeight() - ui::ArrangementView::minimumHeight - ui::theme::panelGap * 2));
        const auto bottom = area.removeFromBottom(height);
        // The mixer and the device view take the whole bottom panel; otherwise the Clip | Restore tabs.
        if (mixerVisible || showDeviceView)
            panel.setBounds(bottom);
        layoutBottomPanel(mixerVisible || showDeviceView ? juce::Rectangle<int>() : bottom);
        detailDivider->setBounds(area.removeFromBottom(ui::theme::panelGap * 2));
    }
    else
    {
        layoutBottomPanel({});
    }

    arrangement.setBounds(area);
    if (overviewVisible)
    {
        overview.setBounds(overviewRow.withWidth(arrangement.getLaneWidth()));
        overviewHeader.setBounds(overviewRow.withTrimmedLeft(arrangement.getLaneWidth()));
    }
}

// --- loading and saving --------------------------------------------------------------------
namespace
{
bool isProjectFile(const juce::File& f) { return f.hasFileExtension(io::ProjectSerialiser::fileExtension); }
} // namespace

void MainComponent::loadFile(const juce::File& file)
{
    // Audio into an edit that already has some, or has tracks waiting for some: add it, nothing to
    // discard. A selected empty track gets the file; otherwise it goes on a new track at the end.
    if (!isProjectFile(file) && (edit.hasSource() || !edit.getTracks().empty()))
    {
        std::optional<juce::Uuid> intoTrack;
        if (const auto selected = editorState.getSelectedTrack())
            if (const auto* track = edit.findTrack(*selected); track != nullptr && track->clips.empty())
                intoTrack = track->id;
        addAudioTracks({file}, std::nullopt, std::nullopt, intoTrack);
        return;
    }

    confirmDiscardChanges(
        [this, file]
        {
            if (isProjectFile(file))
                openProject(file);
            else
                loadAudioFiles({file});
        });
}

void MainComponent::loadAudioFiles(const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
        return;
    engine.stopPreview();

    engine::TrackLoader::Request request;
    request.files = files;
    request.newEdit = true;
    trackLoader.load(std::move(request), [this](const engine::TrackLoader::Outcome& o) { audioFilesLoaded(o); });
    statusBar.setMessage("Loading " + files.getFirst().getFileName() + "...");
}

void MainComponent::addAudioTracks(const juce::Array<juce::File>& files, std::optional<int> insertIndex,
                                   std::optional<double> downbeatAtBeats, std::optional<juce::Uuid> intoTrack)
{
    if (files.isEmpty())
        return;
    engine.stopPreview();

    // Decoded in the background; the tracks appear (as one undo step) once every file is ready.
    engine::TrackLoader::Request request;
    request.files = files;
    request.insertIndex = insertIndex;
    request.downbeatAtBeats = downbeatAtBeats;
    request.intoTrack = intoTrack;
    trackLoader.load(std::move(request), [this](const engine::TrackLoader::Outcome& o) { audioFilesLoaded(o); });
    statusBar.setMessage("Loading " +
                         (files.size() == 1 ? files.getFirst().getFileName() : juce::String(files.size()) + " files") +
                         "...");
}

void MainComponent::audioFilesLoaded(const engine::TrackLoader::Outcome& outcome)
{
    if (outcome.cancelled)
    {
        statusBar.setMessage("Cancelled loading");
        return;
    }

    const bool detect = ui::GeneralSettingsPage::getDetectTempoOnLoad(settings);
    auto added = outcome.tracks;
    if (outcome.startedNewEdit)
    {
        // A new edit: nothing to save yet; the rest of the files were added on top of it.
        projectFile = juce::File();
        savedState = outcome.newEditState;
        resetViewAfterLoad();
        if (const auto* primary = edit.getPrimarySource())
            analyseSource(primary->id, detect);
        if (!added.isEmpty())
            added.remove(0);
    }

    if (!added.isEmpty())
    {
        editorState.setSelectedTracks(added);
        editorState.setTimeSelection(std::nullopt);
        if (const auto* track = edit.findTrack(added.getFirst()); track != nullptr && !track->clips.empty())
            editorState.selectClip(track->clips.front().id);

        // Detect each new file's tempo and bar 1 so its grid lines up with the project's.
        for (const auto& id : added)
            if (const auto* track = edit.findTrack(id); track != nullptr && !track->clips.empty())
                analyseSource(track->clips.front().sourceId, detect);
    }

    if (!outcome.errors.isEmpty())
        statusBar.setMessage(outcome.errors.joinIntoString("; "));
    else if (outcome.tracks.size() == 1)
        statusBar.setMessage((outcome.startedNewEdit ? "Loaded " : "Added ") + outcome.files.getFirst().getFileName());
    else if (!outcome.tracks.isEmpty())
        statusBar.setMessage((outcome.startedNewEdit ? "Loaded " : "Added ") + juce::String(outcome.tracks.size()) +
                             " tracks");
}

void MainComponent::filesDroppedOnArrangement(const juce::Array<juce::File>& files, int insertIndex,
                                              std::optional<juce::Uuid> intoTrack, double beat)
{
    if (files.isEmpty())
        return;

    // Into an edit with no tracks at all the first file starts the edit, as when opening it (an edit
    // without tracks has nothing to save, so there is nothing to confirm).
    if (edit.getTracks().empty())
    {
        loadAudioFiles(files);
        return;
    }

    // Until a file sets the tempo, beats don't mean much: the first file goes on the first bar line.
    // The beat was snapped to a bar by the arrangement when quantise is on.
    addAudioTracks(files, insertIndex, edit.hasSource() ? std::optional<double>(beat) : std::nullopt, intoTrack);
}

// --- stems ----------------------------------------------------------------------------------
void MainComponent::updateStemsPanel()
{
    const model::Track* track = nullptr;
    if (const auto selected = editorState.getSelectedTrack())
        track = edit.findTrack(*selected);
    // An empty track has nothing to separate: fall back to the first track with audio.
    if (track == nullptr || track->clips.empty())
    {
        track = nullptr;
        for (const auto& t : edit.getTracks())
            if (!t.clips.empty())
            {
                track = &t;
                break;
            }
    }
    const auto* source = track != nullptr ? edit.findSource(track->clips.front().sourceId) : nullptr;
    if (track == nullptr || source == nullptr)
    {
        stemsPanel.setTrack(std::nullopt);
        return;
    }
    stemsPanel.setTrack(ui::StemsPanel::TrackInfo{track->id, track->name, source->file, track->colour});
}

bool MainComponent::areStemModelsInstalled(ai::StemQuality quality) const
{
    return engine::areModelsInstalled(ai::ModelCatalogue::getModelsFor(quality), modelStore);
}

void MainComponent::showStemsWizard(ui::StemsSetupWizard::Step step, std::optional<ai::StemQuality> quality)
{
    if (modelInstallJob == 0)
    {
        if (quality)
            stemsWizard.setSelectedQuality(*quality);
        stemsWizard.showStep(step);
    }
    stemsPanel.setOverlay(&stemsWizard);
}

void MainComponent::installStemModels(ai::StemQuality quality)
{
    if (modelInstallJob != 0)
        return;

    auto job = std::make_unique<engine::ModelInstallJob>(ai::ModelCatalogue::getModelsFor(quality), modelStore);
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    job->onProgress = [safe](int index, float progress, double, const juce::String&)
    {
        if (safe != nullptr)
            safe->stemsWizard.setDownloadProgress(index, progress);
    };
    job->onFinished = [safe](juce::Result result)
    {
        if (safe == nullptr)
            return;
        safe->modelInstallJob = 0;
        safe->stemsWizard.setInstallResult(result);
        if (safe->settingsWindow != nullptr)
            if (auto* page = dynamic_cast<ui::ModelsSettingsPage*>(
                    safe->settingsWindow->findPage(ui::ModelsSettingsPage::pageId)))
                page->refresh();
    };
    modelInstallJob = engine::ModelInstallJob::start(jobQueue, std::move(job));
}

void MainComponent::separateStems(const ui::StemSeparationRequest& request)
{
    if (const auto& track = stemsPanel.getTrack())
        separateTrack(track->id, request.quality, request.stems);
}

bool MainComponent::separateTrack(const juce::Uuid& trackId, ai::StemQuality quality, std::vector<ai::Stem> stems)
{
    // Guitar and piano only come from Ultra: below it they are left out.
    stems.erase(std::remove_if(stems.begin(), stems.end(),
                               [quality](ai::Stem stem) { return !ai::isStemAvailable(quality, stem); }),
                stems.end());

    // The Stems panel's busy state covers both the separation and the adding of its stems.
    if (stems.empty() || stemsPanel.isBusy())
        return false;
    const auto* track = edit.findTrack(trackId);
    if (track == nullptr || track->clips.empty())
        return false;
    const auto* source = edit.findSource(track->clips.front().sourceId);
    if (source == nullptr)
        return false;

    if (!areStemModelsInstalled(quality))
    {
        // Show this track in the Stems section, with the wizard over it to download the models.
        if (const auto& shown = stemsPanel.getTrack(); !shown || shown->id != trackId)
            editorState.selectTrack(trackId);
        showSection(ui::Section::stems);
        showStemsWizard(ui::StemsSetupWizard::Step::quality, quality);
        return false;
    }

    const auto progressLabel = "Separating " + source->file.getFileName() + "...";
    stemTrack = trackId;
    stemsPanel.setBusy(true);
    stemsPanel.setProgress(-1.0f);
    stemsPanel.setStatus(progressLabel);
    statusBar.setProgress(progressLabel, -1.0f);

    // Live previews: the job fills one row per stem in the Stems panel as it writes them, with audio
    // to audition in scratch files that go when the preview does.
    endStemAudition();
    auto preview = std::make_shared<engine::StemPreview>(stems, engine::StemPreview::getDefaultSpoolFolder());
    stemsPanel.setStemPreview(preview);
    engine::StemSeparationRequest job{source->file, quality, std::move(stems)};
    engine::StemSeparationOptions stemOptions;
    stemOptions.observer = preview;
    stemOptions.acceleration = ai::AccelerationSettings::get(settings);

    // "Instant stems": separate from where the playhead is in this source first, when it is over one
    // of the track's clips of it, then wrap round to the start.
    const auto playhead = engine.getPositionBeats();
    for (const auto& clip : track->clips)
        if (clip.sourceId == source->id && playhead >= clip.timelineStartBeats && playhead < edit.getClipEndBeats(clip))
        {
            stemOptions.startSeconds = std::max(0.0, edit.clipBeatToSourceSeconds(clip, playhead));
            break;
        }
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    stemJob = jobQueue.add(
        std::make_unique<engine::StemSeparationJob>(
            std::move(job),
            [safe, preview](engine::StemSeparationResult result)
            {
                if (safe == nullptr)
                    return;
                safe->stemJob = 0;
                safe->endStemAudition();
                // No preview when the stems came from the cache (nothing was
                // separated), or when it failed or was cancelled.
                if (result.result.failed() || !preview->hasStarted())
                    if (safe->stemsPanel.getStemPreviewList().getPreview() == preview)
                        safe->stemsPanel.setStemPreview(nullptr);
                if (result.result.failed())
                {
                    safe->stemsPanel.setBusy(false);
                    safe->statusBar.clearProgress();
                    if (!core::Job::isCancelledResult(result.result))
                    {
                        safe->stemsPanel.setStatus(result.result.getErrorMessage(), true);
                        safe->statusBar.setMessage("Stem separation failed: " + result.result.getErrorMessage());
                    }
                    else
                    {
                        safe->stemsPanel.setStatus("Cancelled.");
                        safe->statusBar.setMessage("Stem separation cancelled");
                    }
                    return;
                }
                std::vector<std::pair<juce::String, juce::File>> files;
                for (const auto& stem : result.stems)
                    files.emplace_back(ai::getStemName(stem.stem), stem.file);
                safe->importStems(safe->stemTrack, std::move(files));
            },
            std::move(stemOptions)),
        {},
        [safe, progressLabel](double progress, const juce::String& status)
        {
            // Progress always arrives before completion, while stemJob is still set.
            if (safe == nullptr || safe->stemJob == 0)
                return;
            // The phase and engine ("Preparing the GPU...", "Separating on the
            // GPU, 4.2x real time"); otherwise "Separating <file>...".
            const bool phaseStatus = status.startsWith("Preparing") || status.startsWith("Checking the GPU") ||
                                     status.startsWith("Separating on") || status.startsWith("Loading the model");
            const auto label = phaseStatus ? status : progressLabel;
            safe->stemsPanel.setStatus(label);
            safe->stemsPanel.setProgress(static_cast<float>(progress));
            safe->statusBar.setProgress(label, static_cast<float>(progress));
        });
    return true;
}

void MainComponent::cancelStemSeparation()
{
    endStemAudition();
    if (stemJob != 0)
        jobQueue.cancel(stemJob);
    stemImporter.cancelAll();
}

bool MainComponent::auditionStem(size_t stem, juce::int64 startSample)
{
    stemAuditionSerial = 0;
    const auto& preview = stemsPanel.getStemPreviewList().getPreview();
    if (preview == nullptr)
        return false;
    const auto rate = preview->getSampleRate();
    // Within a stretch that is separated now (the stretches may start anywhere when separating from
    // the playhead): the one clicked, else the next ready one. The source ends where it ends.
    const auto range = preview->getAudibleRange(stem, startSample);
    if (!range.has_value() || rate <= 0.0)
        return false;
    const auto start = range->contains(startSample) ? startSample : range->start;
    auto source = preview->createAudition(stem, start);
    if (source == nullptr)
        return false;
    if (!engine.previewSource(std::move(source), rate, static_cast<double>(start) / rate))
        return false;
    stemAuditionSerial = engine.getPreviewSerial();
    return true;
}

void MainComponent::stopStemAudition()
{
    if (stemAuditionSerial != 0 && engine.isPreviewing() && engine.getPreviewSerial() == stemAuditionSerial)
        engine.stopPreview();
    stemAuditionSerial = 0;
}

void MainComponent::endStemAudition()
{
    stopStemAudition();
    stemsPanel.getStemPreviewList().auditionStopped();
}

void MainComponent::setUpStemMenuActions()
{
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    stemMenuActions.getBlockedReason = [safe]() -> juce::String
    {
        if (safe == nullptr)
            return "unavailable";
        if (safe->stemsPanel.isBusy())
            return "a separation is already running";
        if (safe->modelInstallJob != 0)
            return "models are still downloading";
        return {};
    };
    stemMenuActions.describePanelStems = [safe]() -> juce::String
    {
        juce::StringArray names;
        if (safe != nullptr)
            for (const auto stem : safe->stemsPanel.getRequest().stems)
                names.add(ai::getStemName(stem));
        return names.joinIntoString(", ");
    };
    stemMenuActions.describePanelQuality = [safe]() -> juce::String
    {
        if (safe == nullptr)
            return {};
        return ui::getQualityName(safe->stemsPanel.getQuality());
    };
    stemMenuActions.separate =
        [safe](const juce::Uuid& trackId, std::vector<ai::Stem> stems, std::optional<ai::StemQuality> chosen)
    {
        if (safe == nullptr)
            return;
        // The quality (unless the menu chose one) and, for the panel-choice items, the stems set in the
        // Stems panel. The panel's ticks are taken as they are: separateTrack() drops what the quality
        // can't make.
        const auto quality = chosen.value_or(safe->stemsPanel.getQuality());
        if (stems.empty())
            for (const auto stem : {ai::Stem::vocals, ai::Stem::drums, ai::Stem::bass, ai::Stem::other,
                                    ai::Stem::guitar, ai::Stem::piano, ai::Stem::instrumental})
                if (safe->stemsPanel.isStemTicked(stem))
                    stems.push_back(stem);
        if (stems.empty())
            return;
        // Without the models this shows the setup wizard; the separation then waits for it to finish.
        PendingSeparation pending{trackId, stems};
        if (!safe->separateTrack(trackId, quality, std::move(stems)) &&
            safe->stemsPanel.getOverlay() == &safe->stemsWizard)
            safe->pendingSeparation = std::move(pending);
    };
    stemMenuActions.cancel = [safe]
    {
        if (safe != nullptr)
            safe->cancelStemSeparation();
    };
    arrangement.setStemMenuActions(&stemMenuActions);
}

void MainComponent::importStems(const juce::Uuid& trackId, std::vector<std::pair<juce::String, juce::File>> stemFiles)
{
    const auto* track = edit.findTrack(trackId);
    if (track == nullptr || stemFiles.empty())
    {
        stemsPanel.setBusy(false);
        statusBar.clearProgress();
        return;
    }
    engine.stopPreview();

    std::vector<engine::StemImporter::StemFile> stems;
    for (auto& [name, file] : stemFiles)
        stems.push_back({name, std::move(file)});

    stemsPanel.setBusy(true);
    stemsPanel.setProgress(-1.0f);
    stemsPanel.setStatus("Adding stems to the arrangement...");
    statusBar.setProgress("Adding stems below " + track->name + "...", -1.0f);
    stemImporter.importStems(trackId, std::move(stems),
                             [this, trackName = track->name](const engine::StemImporter::Outcome& outcome)
                             {
                                 stemsPanel.setBusy(false);
                                 statusBar.clearProgress();
                                 if (outcome.cancelled)
                                 {
                                     stemsPanel.setStatus("Cancelled.");
                                     statusBar.setMessage("Stem separation cancelled");
                                     return;
                                 }
                                 if (!outcome.errors.isEmpty())
                                 {
                                     stemsPanel.setStatus(outcome.errors.joinIntoString(" "), true);
                                     statusBar.setMessage(outcome.errors.joinIntoString(" "));
                                 }
                                 else
                                 {
                                     const auto added = juce::String(static_cast<int>(outcome.tracks.size()));
                                     const auto what = added + (outcome.tracks.size() == 1 ? " stem" : " stems");
                                     stemsPanel.setStatus("Added " + what + ".");
                                     stemsPanel.getStemPreviewList().setNote("Added below " + trackName);
                                     statusBar.setMessage("Added " + what + " below " + trackName);
                                 }
                             });
}

void MainComponent::insertTrack()
{
    // Ableton puts it below the selected track; otherwise at the end.
    std::optional<int> index;
    if (const auto selected = editorState.getSelectedTrack())
        if (const auto i = edit.indexOfTrack(*selected))
            index = *i + 1;

    const auto id = edit.addTrack({}, index);
    editorState.clearClipSelection();
    editorState.setTimeSelection(std::nullopt);
    editorState.selectTrack(id);
}

juce::String MainComponent::getEditName() const
{
    const auto* primary = edit.getPrimarySource();
    return primary != nullptr ? primary->file.getFileNameWithoutExtension() : juce::String();
}

void MainComponent::invokeCommandsNamed(const juce::StringArray& names)
{
    for (const auto& name : names)
    {
        // "Go To 43.2": put the insert marker and playhead at a timeline time in seconds (so a
        // following "Zoom In" zooms around it).
        if (name.trim().startsWith("Go To "))
        {
            const auto beat =
                name.trim().fromFirstOccurrenceOf("Go To ", false, false).getDoubleValue() / edit.secondsPerBeat();
            editorState.setInsertMarkerBeats(beat);
            engine.setPositionBeats(beat);
            arrangement.scrollToBeat(beat);
            continue;
        }
        for (int i = 0; i < commandManager.getNumCommands(); ++i)
            if (const auto* info = commandManager.getCommandForIndex(i);
                info != nullptr && info->shortName == name.trim())
                commandManager.invokeDirectly(info->commandID, false);
    }
}

void MainComponent::openProject(const juce::File& file)
{
    engine.stopPreview();

    model::Edit::ProjectState project;
    io::ProjectLoadReport report;
    if (const auto result = io::ProjectSerialiser::load(file, project, report); result.failed())
    {
        statusBar.setMessage(result.getErrorMessage());
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Couldn't open project",
                                               result.getErrorMessage(), {}, this);
        return;
    }

    openLoadedProject(file, std::move(project), report, false);
}

void MainComponent::openLoadedProject(const juce::File& file, model::Edit::ProjectState project,
                                      const io::ProjectLoadReport& report, bool markChanged)
{
    relinkThenApply(file, std::move(project), report.missingSources, markChanged);
}

void MainComponent::relinkThenApply(const juce::File& file, model::Edit::ProjectState project,
                                    juce::Array<io::MissingSource> missing, bool markChanged)
{
    if (missing.isEmpty())
    {
        applyProject(file, std::move(project), markChanged);
        return;
    }

    // An audio file has moved: ask where it is now, one file at a time.
    const auto next = missing.removeAndReturn(0);
    fileChooser =
        std::make_unique<juce::FileChooser>("Locate \"" + next.file.getFileName() + "\"",
                                            next.file.getParentDirectory(), engine.getAudioFormats().getReadWildcard());
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this, file, project, missing, next](const juce::FileChooser& fc) mutable
                             {
                                 if (!fc.getResult().existsAsFile())
                                 {
                                     statusBar.setMessage("Didn't open the project: " + next.file.getFileName() +
                                                          " is missing");
                                     return;
                                 }
                                 for (auto& s : project.sources)
                                     if (s.id == next.sourceId)
                                         s.file = fc.getResult();
                                 // Relinked, so it differs from the file on disk until saved.
                                 relinkThenApply(file, std::move(project), std::move(missing), true);
                             });
}

void MainComponent::applyProject(const juce::File& file, model::Edit::ProjectState project, bool markChanged)
{
    // Decoded lengths replace the saved ones (a file may have been relinked or re-exported).
    if (const auto result = engine.prepareProject(project); result.failed())
    {
        statusBar.setMessage(result.getErrorMessage());
        return;
    }
    edit.loadProjectState(project);

    projectFile = file;
    // A relinked or recovered project differs from the file on disk until it's saved again.
    savedState = markChanged ? model::Edit::ProjectState{} : edit.getProjectState();
    resetViewAfterLoad();
    statusBar.setMessage(file != juce::File() ? "Opened " + file.getFileName() : juce::String("Opened"));
}

void MainComponent::resetViewAfterLoad()
{
    editorState.clearClipSelection();
    editorState.clearTrackSelection();
    editorState.setTimeSelection(std::nullopt);
    editorState.setInsertMarkerBeats(0.0);
    for (const auto& track : edit.getTracks())
    {
        if (!track.clips.empty())
        {
            editorState.selectClip(track.clips.front().id);
            editorState.selectTrack(track.id);
            break;
        }
    }

    arrangement.zoomToFit();
    updateTitle();
}

void MainComponent::openFileChooser()
{
    const auto start = projectFile != juce::File() ? projectFile.getParentDirectory()
                                                   : juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    fileChooser = std::make_unique<juce::FileChooser>("Open a project or audio file", start,
                                                      juce::String("*") + io::ProjectSerialiser::fileExtension + ";" +
                                                          engine.getAudioFormats().getReadWildcard());

    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 if (fc.getResult().existsAsFile())
                                     loadFile(fc.getResult());
                             });
}

bool MainComponent::hasUnsavedChanges() const { return edit.hasSource() && !(edit.getProjectState() == savedState); }

bool MainComponent::writeProject(const juce::File& file)
{
    if (const auto result = io::ProjectSerialiser::save(edit.getProjectState(), file); result.failed())
    {
        statusBar.setMessage(result.getErrorMessage());
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Couldn't save project",
                                               result.getErrorMessage(), {}, this);
        return false;
    }

    projectFile = file;
    savedState = edit.getProjectState();
    recovery.clear();
    updateTitle();
    statusBar.setMessage("Saved " + file.getFileName());
    return true;
}

void MainComponent::saveProject(std::function<void()> onSaved)
{
    if (!edit.hasSource())
        return;
    if (projectFile == juce::File())
    {
        saveProjectAs(std::move(onSaved));
        return;
    }
    if (writeProject(projectFile) && onSaved)
        onSaved();
}

void MainComponent::saveProjectAs(std::function<void()> onSaved)
{
    if (!edit.hasSource())
        return;

    const auto suggested =
        projectFile != juce::File()
            ? projectFile
            : edit.getPrimarySource()->file.getSiblingFile(getEditName() + io::ProjectSerialiser::fileExtension);
    fileChooser = std::make_unique<juce::FileChooser>("Save project", suggested,
                                                      juce::String("*") + io::ProjectSerialiser::fileExtension);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                 juce::FileBrowserComponent::warnAboutOverwriting,
                             [this, afterSave = std::move(onSaved)](const juce::FileChooser& fc)
                             {
                                 auto file = fc.getResult();
                                 if (file == juce::File())
                                     return; // cancelled
                                 file = file.withFileExtension(io::ProjectSerialiser::fileExtension);
                                 if (writeProject(file) && afterSave)
                                     afterSave();
                             });
}

void MainComponent::confirmDiscardChanges(std::function<void()> proceed)
{
    if (!hasUnsavedChanges())
    {
        proceed();
        return;
    }

    const auto name = projectFile != juce::File() ? projectFile.getFileName() : getEditName();
    enum Choice
    {
        cancel = 0,
        save = 1,
        discard = 2
    };

    auto* window = new juce::AlertWindow("Save changes?", "Do you want to save the changes to \"" + name + "\" first?",
                                         juce::MessageBoxIconType::QuestionIcon, this);
    window->addButton("Save", save, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Don't Save", discard);
    window->addButton("Cancel", cancel, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true,
                            juce::ModalCallbackFunction::create(
                                [safe, next = std::move(proceed)](int choice)
                                {
                                    if (safe == nullptr)
                                        return;
                                    if (choice == save)
                                        safe->saveProject(next);
                                    else if (choice == discard)
                                        next();
                                }),
                            true);
}

void MainComponent::updateTitle()
{
    juce::String name = "GEdit Studio";
    if (projectFile != juce::File())
        name = projectFile.getFileNameWithoutExtension();
    else if (edit.hasSource())
        name = getEditName();

    const auto title = name == "GEdit Studio" ? name : name + (hasUnsavedChanges() ? "*" : "") + " - GEdit Studio";
    if (title != lastTitle && onTitleChanged)
        onTitleChanged(title);
    lastTitle = title;
}

// --- transport ------------------------------------------------------------------------------
// Ableton-style: Space plays from the insert marker and, on stop, the playhead returns there.
// Shift+Space continues from wherever playback stopped.
void MainComponent::play(bool fromInsertMarker)
{
    engine.stopPreview();
    if (fromInsertMarker)
        engine.setPositionBeats(editorState.getInsertMarkerBeats());
    engine.play();
}

void MainComponent::stop()
{
    engine.stopPreview();
    engine.stop();
    engine.setPositionBeats(editorState.getInsertMarkerBeats());
}

void MainComponent::togglePlayback(bool fromInsertMarker)
{
    // Space always silences a browser preview first, so there's always a way to stop it.
    if (engine.isPreviewing())
    {
        engine.stopPreview();
        if (!engine.isPlaying())
            return;
    }

    if (engine.isPlaying())
    {
        engine.stop();
        if (fromInsertMarker)
            engine.setPositionBeats(editorState.getInsertMarkerBeats());
    }
    else
    {
        play(fromInsertMarker);
    }
}

// --- editing --------------------------------------------------------------------------------
std::optional<model::BeatRange> MainComponent::getActionRange() const
{
    if (const auto& sel = editorState.getTimeSelection())
        return sel;

    std::optional<model::BeatRange> range;
    for (const auto& id : editorState.getSelectedClips())
    {
        if (const auto* c = edit.findClip(id))
        {
            const auto r = edit.getClipRange(*c);
            range = range ? model::BeatRange{juce::jmin(range->start, r.start), juce::jmax(range->end, r.end)} : r;
        }
    }
    return range;
}

juce::Array<juce::Uuid> MainComponent::getActionTracks() const
{
    auto tracks = editorState.getSelectedTracks();
    for (const auto& id : editorState.getSelectedClips())
        if (const auto* track = edit.findTrackOfClip(id))
            tracks.addIfNotAlreadyThere(track->id);
    if (tracks.isEmpty())
        for (const auto& track : edit.getTracks())
            tracks.add(track.id);
    return tracks;
}

void MainComponent::split()
{
    // Like Ableton: only the selected tracks (and those holding selected clips) are split.
    const auto tracks = getActionTracks();

    if (const auto& sel = editorState.getTimeSelection())
    {
        edit.splitRange(*sel, tracks);
        statusBar.setMessage("Split at selection");
    }
    else if (!edit.splitAt(editorState.getInsertMarkerBeats(), tracks).isEmpty())
    {
        statusBar.setMessage("Split clip");
    }
}

void MainComponent::deleteSelection()
{
    if (const auto& sel = editorState.getTimeSelection())
        edit.clearRange(*sel);
    else if (!editorState.getSelectedClips().isEmpty())
        edit.deleteClips(editorState.getSelectedClips());
    else if (!editorState.getSelectedTracks().isEmpty())
    {
        // Nothing else selected: Delete removes the selected tracks, as in Ableton.
        if (ui::deleteSelectedTracks(edit, editorState))
            statusBar.setMessage("Deleted track");
        return;
    }
    else
        return;

    editorState.clearClipSelection();
}

// --- settings -------------------------------------------------------------------------------
void MainComponent::showSettings(const juce::String& pageId)
{
    if (settingsWindow == nullptr)
    {
        // Every page, in sidebar order.
        settingsWindow = std::make_unique<ui::SettingsWindow>();

        auto general = std::make_unique<ui::GeneralSettingsPage>(settings);
        general->onAutosaveChanged = [this](int seconds) { setAutosaveInterval(seconds); };
        settingsWindow->addPage(std::move(general));
        settingsWindow->addPage(std::make_unique<ui::AudioSettingsPage>(engine.getDeviceManager()));

        auto models = std::make_unique<ui::ModelsSettingsPage>(modelStore.getFolder());
        models->setSettings(&settings);
        for (const auto quality : ai::getStemQualities())
            models->setCatalogue(quality, ai::ModelCatalogue::getModelsFor(quality));
        models->onOpenWizard = [this]
        {
            showSection(ui::Section::stems);
            showStemsWizard(ui::StemsSetupWizard::Step::welcome);
        };
        models->onDownloadRequested = [this, page = juce::Component::SafePointer<ui::ModelsSettingsPage>(models.get())](
                                          const ai::ModelInfo& model)
        {
            auto job = std::make_unique<engine::ModelInstallJob>(std::vector<ai::ModelInfo>{model}, modelStore);
            const auto fileName = model.fileName;
            job->onProgress = [page, fileName](int, float progress, double, const juce::String&)
            {
                if (page != nullptr)
                    page->setDownloadProgress(fileName, progress);
            };
            job->onFinished = [page, fileName](juce::Result result)
            {
                if (page == nullptr)
                    return;
                page->setDownloadProgress(fileName, -1.0f);
                page->refresh();
                if (result.failed() && !core::Job::isCancelledResult(result))
                    page->showError(result.getErrorMessage());
            };
            page->setDownloadProgress(fileName, 0.0f);
            engine::ModelInstallJob::start(jobQueue, std::move(job));
        };
        settingsWindow->addPage(std::move(models));
    }
    settingsWindow->showPage(pageId, this);
}

void MainComponent::setAutosaveInterval(int seconds)
{
    if (seconds > 0)
        autosaveTimer.startTimer(seconds * 1000);
    else
        autosaveTimer.stopTimer();
}

// --- autosave and crash recovery ------------------------------------------------------------
void MainComponent::autosave()
{
    if (!hasUnsavedChanges())
    {
        recovery.clear();
        return;
    }

    const auto state = edit.getProjectState();
    if (state == lastAutosave)
        return;
    if (recovery.save(state, projectFile).wasOk())
        lastAutosave = state;
}

void MainComponent::offerRecovery()
{
    const auto orphans = recovery.findOrphans();
    if (orphans.isEmpty())
        return;

    const auto orphan = orphans.getFirst();
    enum Choice
    {
        later = 0,
        recover = 1,
        discard = 2
    };

    auto* window = new juce::AlertWindow("Recover unsaved work?",
                                         "GEdit Studio didn't close properly. Recover the unsaved changes to " +
                                             orphan.getDisplayName() + " (autosaved " +
                                             orphan.savedAt.toString(true, true, false) + ")?",
                                         juce::MessageBoxIconType::QuestionIcon, this);
    window->addButton("Recover", recover, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Discard", discard);
    window->addButton("Not Now", later, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true,
                            juce::ModalCallbackFunction::create(
                                [safe, orphan](int choice)
                                {
                                    if (safe == nullptr)
                                        return;
                                    if (choice == discard)
                                    {
                                        io::RecoveryStore::discard(orphan);
                                        safe->offerRecovery(); // any others
                                    }
                                    else if (choice == recover)
                                    {
                                        safe->confirmDiscardChanges(
                                            [safe, orphan]
                                            {
                                                if (safe != nullptr)
                                                    safe->recoverFrom(orphan);
                                            });
                                    }
                                }),
                            true);
}

void MainComponent::recoverFrom(const io::RecoveryStore::Orphan& orphan)
{
    model::Edit::ProjectState project;
    io::ProjectLoadReport report;
    if (const auto result = io::RecoveryStore::load(orphan, project, report); result.failed())
    {
        statusBar.setMessage(result.getErrorMessage());
        return;
    }

    // Keep the recovery file if the audio still has to be located: cancelling must not lose the work.
    const bool complete = report.missingSources.isEmpty();
    openLoadedProject(orphan.projectFile, std::move(project), report, true);
    if (complete)
    {
        io::RecoveryStore::discard(orphan); // this session autosaves its own copy from now on
        autosave();
    }
}

// --- tempo and key detection ----------------------------------------------------------------
model::BeatGrid MainComponent::getSourceGrid(const model::Source& source) const
{
    const auto& project = edit.getBeatGrid();
    if (const auto* primary = edit.getPrimarySource(); primary != nullptr && primary->id == source.id)
        return project;
    return edit.getSourceGrid(source);
}

void MainComponent::analyseSource(const juce::Uuid& sourceId, bool applyGrid)
{
    const auto* source = edit.findSource(sourceId);
    if (source == nullptr)
        return;

    const auto* primary = edit.getPrimarySource();
    const bool isPrimary = primary != nullptr && primary->id == sourceId;
    if (isPrimary)
        jobQueue.cancel(analysisJob); // a new first file replaces any earlier analysis of it

    const auto file = source->file;
    const auto gridWhenStarted = getSourceGrid(*source);
    auto job = std::make_unique<engine::AnalysisJob>(audioFormats, &analysisCache, file);
    const auto result = job->getResult();

    juce::Component::SafePointer<MainComponent> safe(this);
    const auto jobId =
        jobQueue.add(std::move(job),
                     [safe, result, sourceId, file, applyGrid, gridWhenStarted](const juce::Result& outcome)
                     {
                         if (safe == nullptr || core::Job::isCancelledResult(outcome))
                             return;
                         if (outcome.failed())
                         {
                             safe->statusBar.setMessage("Couldn't detect the tempo: " + outcome.getErrorMessage());
                             return;
                         }
                         safe->analysisFinished(sourceId, file, *result, applyGrid, gridWhenStarted);
                     });
    if (isPrimary)
        analysisJob = jobId;
}

void MainComponent::analysisFinished(const juce::Uuid& sourceId, const juce::File& file,
                                     const dsp::analysis::TrackAnalysis& analysis, bool applyGrid,
                                     const model::BeatGrid& gridWhenStarted)
{
    const auto* source = edit.findSource(sourceId);
    if (source == nullptr || source->file != file)
        return; // removed or replaced meanwhile

    // The beats and transients, for warp markers (issue #34).
    editorState.setSourceBeats(sourceId, {analysis.trackedBeatTimes, analysis.transientTimes});

    const auto* primary = edit.getPrimarySource();
    const bool isPrimary = primary != nullptr && primary->id == sourceId;

    juce::String message;
    if (!isPrimary)
        message << file.getFileNameWithoutExtension() << ": ";
    const bool confident = analysis.hasTempo() && analysis.tempoConfidence >= minimumTempoConfidence;
    if (!analysis.hasTempo())
        message << "No steady beat found: set the BPM and bar 1 by hand";
    else
        message << "Detected " << juce::String(analysis.bpm, 2) << " BPM";

    // Only touch the grid if the user hasn't changed it while the analysis ran. The key is the
    // file's own, so it is always stored; both go in one undo step.
    const bool applyTempo = applyGrid && confident && getSourceGrid(*source) == gridWhenStarted;
    const auto key = analysis.key
                         ? std::optional<model::SourceKey>(model::SourceKey{analysis.key->tonic, analysis.key->isMinor})
                         : std::nullopt;
    const bool wasSaved = !hasUnsavedChanges();
    edit.beginGesture(applyTempo ? "Detect Tempo and Key" : "Detect Key");
    if (applyTempo)
    {
        // The file's own tempo and bar 1; a first file's detected tempo also becomes the project's
        // (setSourceGrid already does that while the project follows it, which makes this a no-op).
        edit.setSourceGrid(sourceId, analysis.bpm, analysis.firstBeatSeconds);
        if (isPrimary)
            edit.setBeatGrid(
                model::BeatGrid(analysis.bpm, analysis.firstBeatSeconds, edit.getBeatGrid().getBeatsPerBar()));
    }
    edit.setSourceKey(sourceId, key, analysis.keyConfidence);
    edit.endGesture();
    if (wasSaved && isPrimary)
        savedState = edit.getProjectState(); // detection on load isn't an unsaved change
    updateTitle();

    if (applyTempo)
        message << ", bar 1 at "
                << core::timeformat::formatMinSec(analysis.firstBeatSeconds, core::timeformat::Precision::milliseconds);
    else if (analysis.hasTempo() && !confident)
        message << " (low confidence, grid not changed)";

    if (analysis.key && analysis.keyConfidence >= minimumKeyConfidence)
        message << " - key " << analysis.key->getName() << " (" << analysis.key->getCamelot() << ")";

    statusBar.setMessage(message);
    if (isPrimary && edit.getTracks().size() == 1)
        arrangement.zoomToFit();
}

void MainComponent::detectSourceBeats(const juce::Uuid& sourceId)
{
    const auto* source = edit.findSource(sourceId);
    if (source == nullptr)
    {
        editorState.sourceBeatsFailed(sourceId);
        return;
    }

    const auto file = source->file;
    auto job = std::make_unique<engine::AnalysisJob>(audioFormats, &analysisCache, file);
    const auto result = job->getResult();
    juce::Component::SafePointer<MainComponent> safe(this);
    jobQueue.add(std::move(job),
                 [safe, result, sourceId, file](const juce::Result& outcome)
                 {
                     if (safe == nullptr)
                         return;
                     const auto* found = safe->edit.findSource(sourceId);
                     if (outcome.failed() || found == nullptr || found->file != file)
                     {
                         safe->editorState.sourceBeatsFailed(sourceId);
                         if (outcome.failed() && !core::Job::isCancelledResult(outcome))
                             safe->statusBar.setMessage("Couldn't detect the beats: " + outcome.getErrorMessage());
                         return;
                     }
                     safe->editorState.setSourceBeats(sourceId, {result->trackedBeatTimes, result->transientTimes});
                 });
}

// --- export and background jobs --------------------------------------------------------------
void MainComponent::showExportDialog()
{
    if (!edit.hasSource())
        return;
    if (exportWindow != nullptr)
    {
        exportWindow->toFront(true);
        return;
    }
    engine.stopPreview();
    exportWindow = ui::ExportDialog::showDialog(this, edit, editorState, settings, audioFormats, jobQueue);
}

void MainComponent::jobQueueChanged(core::JobQueue&)
{
    // Show the first running job's progress, files being loaded first (they can be cancelled with
    // Esc); the status bar falls back to help text when idle.
    for (auto* queue : {&decodeQueue, &jobQueue})
    {
        for (const auto& job : queue->getJobs())
        {
            if (job.state != core::JobQueue::JobState::running || job.cancelling)
                continue;
            auto text = job.name + "... " + juce::String(juce::roundToInt(job.progress * 100.0)) + "%";
            if (job.status.isNotEmpty())
                text << " (" << job.status << ")";
            if (queue == &decodeQueue)
                text << " - Esc to cancel";
            statusBar.setMessage(text);
            return;
        }
    }
}

bool MainComponent::copySelection()
{
    if (const auto& sel = editorState.getTimeSelection(); sel && !sel->isEmpty())
        clipboard = edit.copyTime(*sel);
    else if (!editorState.getSelectedClips().isEmpty())
        clipboard = edit.copySelectedClips(editorState.getSelectedClips());
    else
        return false;

    statusBar.setMessage("Copied " + juce::String(clipboard.clips.size()) +
                         (clipboard.clips.size() == 1 ? " clip" : " clips"));
    return !clipboard.isEmpty();
}

void MainComponent::cutSelection()
{
    if (copySelection())
    {
        deleteSelection();
        statusBar.setMessage("Cut");
    }
}

void MainComponent::pasteClipboard()
{
    if (clipboard.isEmpty())
        return;

    // At the start of the time selection, otherwise at the insert marker.
    const auto& sel = editorState.getTimeSelection();
    const auto at = sel ? sel->start : editorState.getInsertMarkerBeats();
    // Onto the selected track (and the ones below it), otherwise where it was copied from.
    std::optional<int> trackIndex;
    if (const auto selected = editorState.getSelectedTrack())
        trackIndex = edit.indexOfTrack(*selected);
    const auto pasted = edit.paste(clipboard, at, trackIndex);

    // Like Ableton: the insert marker moves to the end, so pasting again appends.
    editorState.setTimeSelection(std::nullopt);
    editorState.setSelectedClips(pasted);
    editorState.setInsertMarkerBeats(at + clipboard.lengthBeats);
    statusBar.setMessage("Pasted");
}

void MainComponent::deleteTime()
{
    if (const auto range = getActionRange())
    {
        edit.deleteTime(*range);
        editorState.clearClipSelection();
        editorState.setTimeSelection(model::BeatRange{range->start, range->start});
        editorState.setInsertMarkerBeats(range->start);
        statusBar.setMessage("Deleted time");
    }
}

void MainComponent::duplicate()
{
    // Like Ableton, only the selected clips, or the time selection on its own tracks, are copied straight
    // after themselves; other tracks are left alone. The selection moves onto the copy so Cmd+D repeats it.
    const auto range = getActionRange();
    if (!range)
        return;

    const model::BeatRange copy{range->end, range->end + range->length()};
    if (!editorState.getTimeSelection())
    {
        editorState.setSelectedClips(edit.copyClips(editorState.getSelectedClips(), range->length()));
        statusBar.setMessage("Duplicated clip");
        return;
    }

    edit.duplicateRange(*range, getActionTracks());
    editorState.clearClipSelection();
    editorState.setTimeSelection(copy);
    statusBar.setMessage("Duplicated selection");
}

void MainComponent::insertSilence()
{
    if (const auto range = getActionRange())
        edit.insertSilence(*range);
}

void MainComponent::loopSelection()
{
    if (const auto range = getActionRange())
        edit.setLoop({*range, true});
}

void MainComponent::selectAll()
{
    editorState.setTimeSelection(model::BeatRange{0.0, edit.getLengthBeats()});
    juce::Array<juce::Uuid> ids, tracks;
    for (const auto& t : edit.getTracks())
    {
        tracks.add(t.id);
        for (const auto& c : t.clips)
            ids.add(c.id);
    }
    editorState.setSelectedTracks(tracks);
    editorState.setSelectedClips(ids);
}

void MainComponent::editChanged()
{
    // Drop selections that refer to clips undo/delete removed.
    juce::Array<juce::Uuid> alive;
    for (const auto& id : editorState.getSelectedClips())
        if (edit.findClip(id) != nullptr)
            alive.add(id);
    if (alive.size() != editorState.getSelectedClips().size())
        editorState.setSelectedClips(alive);

    juce::Array<juce::Uuid> aliveTracks;
    for (const auto& id : editorState.getSelectedTracks())
        if (edit.findTrack(id) != nullptr)
            aliveTracks.add(id);
    editorState.setSelectedTracks(aliveTracks);

    // Drop waveforms of files no track uses any more.
    juce::Array<juce::File> files;
    for (const auto& s : edit.getSources())
        files.add(s.file);
    thumbnails.retainOnly(files);

    commandManager.commandStatusChanged();
    updateTitle();
    updateStemsPanel();
    updateRestoreView();
}

void MainComponent::changeListenerCallback(juce::ChangeBroadcaster*)
{
    commandManager.commandStatusChanged();
    updateStemsPanel();
    updateRestoreView();
}

// --- commands -------------------------------------------------------------------------------
void MainComponent::getAllCommands(juce::Array<juce::CommandID>& commands)
{
    commands.addArray({cmdOpen,          cmdSave,          cmdSaveAs,          cmdExportAudio,     cmdDetectTempo,
                       cmdCut,           cmdCopy,          cmdPaste,           cmdPlayStop,        cmdContinue,
                       cmdSplit,         cmdDelete,        cmdDeleteTime,      cmdDuplicate,       cmdInsertSilence,
                       cmdLoopSelection, cmdToggleLoop,    cmdSelectAll,       cmdDeselect,        cmdUndo,
                       cmdRedo,          cmdZoomIn,        cmdZoomOut,         cmdZoomFit,         cmdToggleBrowser,
                       cmdToggleDetail,  cmdToggleFollow,  cmdToggleMetronome, cmdSearch,          cmdWaveZoomIn,
                       cmdWaveZoomOut,   cmdWaveZoomReset, cmdTrackFill,       cmdToggleQuantise,  cmdInsertTrack,
                       cmdDeleteTrack,   cmdToggleMixer,   cmdToggleOverview,  cmdOverviewFollows, cmdSettings,
                       cmdToggleDevices});
    for (int id = cmdSectionFirst; id <= cmdSectionLast; ++id)
        commands.add(id);
}

void MainComponent::getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using KP = juce::KeyPress;
    using MK = juce::ModifierKeys;
    const auto cmd = MK::commandModifier;
    const bool hasSource = edit.hasSource();
    const bool hasRange = getActionRange().has_value();
    const bool hasSelectedTracks = !editorState.getSelectedTracks().isEmpty();

    // One command per section, Cmd+Alt+1..6 (Cmd+1..6 aren't free: Cmd+4 is Quantise).
    if (id >= cmdSectionFirst && id <= cmdSectionLast)
    {
        const auto section = ui::sectionFromNumber(id - cmdSectionFirst + 1).value_or(ui::Section::studio);
        const auto& sectionInfo = ui::getSectionInfo(section);
        info.setInfo(sectionInfo.name, juce::String("Show the ") + sectionInfo.name + " section", "Section", 0);
        info.setTicked(sections.getSection() == section);
        const auto key = ui::SectionSwitcher::getShortcut(section);
        info.addDefaultKeypress(key.getKeyCode(), key.getModifiers());
        return;
    }

    switch (id)
    {
        case cmdOpen:
            info.setInfo("Open...", "Open a project or an audio file to edit", "File", 0);
            info.addDefaultKeypress('o', cmd);
            break;
        case cmdSettings:
            info.setInfo("Settings...", "Choose the audio output and change preferences", "File", 0);
            info.addDefaultKeypress(',', cmd);
            break;
        case cmdExportAudio:
            info.setInfo("Export Audio...", "Render the arrangement, loop or selection to an audio file", "File", 0);
            info.addDefaultKeypress('r', cmd | MK::shiftModifier);
            info.setActive(hasSource);
            break;
        case cmdDetectTempo:
            info.setInfo("Detect Tempo and Key",
                         "Analyse the selected clip's file (or the first one) and set its BPM and bar 1 automatically",
                         "Edit", 0);
            info.setActive(hasSource);
            break;
        case cmdCut:
            info.setInfo("Cut", "Cut the time selection or the selected clips", "Edit", 0);
            info.addDefaultKeypress('x', cmd);
            info.setActive(hasRange);
            break;
        case cmdCopy:
            info.setInfo("Copy", "Copy the time selection or the selected clips", "Edit", 0);
            info.addDefaultKeypress('c', cmd);
            info.setActive(hasRange);
            break;
        case cmdPaste:
            info.setInfo("Paste", "Paste at the insert marker (or the start of the time selection)", "Edit", 0);
            info.addDefaultKeypress('v', cmd);
            info.setActive(hasSource && !clipboard.isEmpty());
            break;
        case cmdSave:
            info.setInfo("Save Project", "Save the edit as a .gedit project", "File", 0);
            info.addDefaultKeypress('s', cmd);
            info.setActive(hasSource);
            break;
        case cmdSaveAs:
            info.setInfo("Save Project As...", "Save the edit as a new .gedit project", "File", 0);
            info.addDefaultKeypress('s', cmd | MK::shiftModifier);
            info.setActive(hasSource);
            break;
        case cmdPlayStop:
            info.setInfo(engine.isPlaying() ? "Stop" : "Play", "Play from the insert marker / stop", "Transport", 0);
            info.addDefaultKeypress(KP::spaceKey, 0);
            break;
        case cmdContinue:
            info.setInfo("Continue Play", "Continue from where playback stopped", "Transport", 0);
            info.addDefaultKeypress(KP::spaceKey, MK::shiftModifier);
            break;
        case cmdSplit:
            info.setInfo("Split", "Split the selected tracks' clips at the insert marker or selection edges", "Edit",
                         0);
            info.addDefaultKeypress('e', cmd);
            info.setActive(hasSource);
            break;
        case cmdDelete:
            info.setInfo("Delete", "Delete the selected clips, clear the selected time or delete the selected tracks",
                         "Edit", 0);
            info.addDefaultKeypress(KP::deleteKey, 0);
            info.addDefaultKeypress(KP::backspaceKey, 0);
            info.setActive(hasRange || hasSelectedTracks);
            break;
        case cmdDeleteTime:
            info.setInfo("Delete Time", "Remove the selected time and close the gap", "Edit", 0);
            info.addDefaultKeypress(KP::deleteKey, cmd | MK::shiftModifier);
            info.addDefaultKeypress(KP::backspaceKey, cmd | MK::shiftModifier);
            info.setActive(hasRange);
            break;
        case cmdDuplicate:
            info.setInfo("Duplicate", "Repeat the selection straight after itself", "Edit", 0);
            info.addDefaultKeypress('d', cmd);
            info.setActive(hasRange);
            break;
        case cmdInsertSilence:
            info.setInfo("Insert Silence", "Insert empty time the length of the selection", "Edit", 0);
            info.addDefaultKeypress('i', cmd);
            info.setActive(hasRange);
            break;
        case cmdLoopSelection:
            info.setInfo("Loop Selection", "Set the loop to the selection and switch it on", "Edit", 0);
            info.addDefaultKeypress('l', cmd);
            info.setActive(hasRange);
            break;
        case cmdToggleLoop:
            info.setInfo("Loop", "Switch the loop on or off", "Transport", 0);
            info.setTicked(edit.getLoop().enabled);
            info.addDefaultKeypress('l', cmd | MK::shiftModifier);
            break;
        case cmdSelectAll:
            info.setInfo("Select All", "Select the whole arrangement", "Edit", 0);
            info.addDefaultKeypress('a', cmd);
            break;
        case cmdDeselect:
            info.setInfo("Deselect", "Clear the selection and cancel loading files", "Edit", 0);
            info.addDefaultKeypress(KP::escapeKey, 0);
            break;
        case cmdUndo:
            info.setInfo("Undo " + edit.getUndoManager().getUndoDescription(), "Undo", "Edit", 0);
            info.addDefaultKeypress('z', cmd);
            info.setActive(edit.getUndoManager().canUndo());
            break;
        case cmdRedo:
            info.setInfo("Redo " + edit.getUndoManager().getRedoDescription(), "Redo", "Edit", 0);
            info.addDefaultKeypress('z', cmd | MK::shiftModifier);
            info.addDefaultKeypress('y', cmd);
            info.setActive(edit.getUndoManager().canRedo());
            break;
        case cmdZoomIn:
            info.setInfo("Zoom In", "Zoom the arrangement in", "View", 0);
            info.addDefaultKeypress('=', 0);
            info.addDefaultKeypress('+', 0);
            break;
        case cmdZoomOut:
            info.setInfo("Zoom Out", "Zoom the arrangement out", "View", 0);
            info.addDefaultKeypress('-', 0);
            break;
        case cmdZoomFit:
            info.setInfo("Zoom to Fit", "Show the whole arrangement", "View", 0);
            info.addDefaultKeypress('z', MK::shiftModifier);
            break;
        case cmdToggleBrowser:
            info.setInfo("Browser", "Show or hide the browser", "View", 0);
            info.setTicked(browserVisible);
            info.addDefaultKeypress('b', cmd | MK::altModifier);
            break;
        case cmdToggleDetail:
            info.setInfo("Clip Detail", "Show or hide the clip detail view", "View", 0);
            info.setTicked(detailVisible && !mixerVisible && !devicesVisible);
            info.addDefaultKeypress('l', cmd | MK::altModifier);
            break;
        case cmdToggleDevices:
            info.setInfo("Devices",
                         "Show the selected track's devices (or the master's) in place of the clip detail view "
                         "(Shift-Tab switches between them)",
                         "View", 0);
            info.setTicked(devicesVisible && !mixerVisible);
            info.addDefaultKeypress(juce::KeyPress::tabKey, MK::shiftModifier);
            info.addDefaultKeypress('d', cmd | MK::altModifier);
            break;
        case cmdToggleFollow:
            info.setInfo("Follow Playhead", "Scroll the arrangement to follow playback", "View", 0);
            info.setTicked(editorState.isFollowEnabled());
            info.addDefaultKeypress('f', cmd | MK::shiftModifier);
            break;
        case cmdToggleMetronome:
            info.setInfo("Metronome", "Click on every beat during playback", "Transport", 0);
            info.setTicked(engine.isMetronomeEnabled());
            info.addDefaultKeypress('m', cmd | MK::shiftModifier);
            break;
        case cmdSearch:
            info.setInfo("Search Browser", "Search for audio files", "View", 0);
            info.addDefaultKeypress('f', cmd);
            break;
        case cmdToggleQuantise:
            info.setInfo("Quantise", "Snap selections, moves, trims and the loop to the grid", "Edit", 0);
            info.setTicked(editorState.isQuantiseEnabled());
            info.addDefaultKeypress('4', cmd);
            break;
        case cmdWaveZoomIn:
            info.setInfo("Taller Waveforms", "Zoom waveforms vertically (also Cmd+Alt+scroll)", "View", 0);
            info.addDefaultKeypress('=', cmd | MK::altModifier);
            info.setActive(editorState.getWaveformZoom() < model::EditorState::maxWaveformZoom);
            break;
        case cmdWaveZoomOut:
            info.setInfo("Shorter Waveforms", "Zoom waveforms back out vertically", "View", 0);
            info.addDefaultKeypress('-', cmd | MK::altModifier);
            info.setActive(editorState.getWaveformZoom() > model::EditorState::minWaveformZoom);
            break;
        case cmdWaveZoomReset:
            info.setInfo("Reset Waveform Zoom", "Show waveforms at their true level", "View", 0);
            info.addDefaultKeypress('0', cmd | MK::altModifier);
            break;
        case cmdTrackFill:
            info.setInfo("Fit Track Heights",
                         "Fit the tracks into the arrangement (drag a track's bottom edge or Alt+scroll over it to "
                         "resize one)",
                         "View", 0);
            info.addDefaultKeypress('h', cmd | MK::altModifier);
            break;
        case cmdInsertTrack:
            info.setInfo("Insert Audio Track", "Add an empty track below the selected one", "Create", 0);
            info.addDefaultKeypress('t', cmd);
            break;
        case cmdDeleteTrack:
            info.setInfo("Delete Track", "Delete the selected tracks", "Edit", 0);
            info.setActive(hasSelectedTracks);
            break;
        case cmdToggleMixer:
            info.setInfo("Mixer", "Show the mixer in place of the clip detail view (Tab switches between them)", "View",
                         0);
            info.setTicked(mixerVisible);
            info.addDefaultKeypress(juce::KeyPress::tabKey, 0);
            info.addDefaultKeypress('m', cmd | MK::altModifier);
            break;
        case cmdToggleOverview:
            info.setInfo("Show Overview",
                         "Show the rendered mix above the arrangement, lined up with its timeline (coloured by "
                         "frequency, with the bar grid and playhead)",
                         "View", 0);
            info.setTicked(overviewVisible);
            info.addDefaultKeypress('o', cmd | MK::altModifier); // as in Ableton Live
            break;
        case cmdOverviewFollows:
            info.setInfo("Overview Follows Arrangement",
                         "Show the same bars as the arrangement at the same zoom in the overview, instead of the "
                         "whole mix",
                         "View", 0);
            info.setTicked(overview.getFollowsView());
            info.setActive(overviewVisible);
            break;
        default: break;
    }
}

bool MainComponent::perform(const InvocationInfo& info)
{
    switch (info.commandID)
    {
        case cmdOpen: openFileChooser(); break;
        case cmdSave: saveProject(); break;
        case cmdCut: cutSelection(); break;
        case cmdExportAudio: showExportDialog(); break;
        case cmdSettings: showSettings(); break;
        case cmdDetectTempo:
        {
            // The focused clip's file, otherwise the first one.
            const auto focused = editorState.getFocusedClip();
            const auto* clip = focused ? edit.findClip(*focused) : nullptr;
            if (clip != nullptr)
                analyseSource(clip->sourceId, true);
            else if (const auto* primary = edit.getPrimarySource())
                analyseSource(primary->id, true);
            break;
        }
        case cmdCopy: copySelection(); break;
        case cmdPaste: pasteClipboard(); break;
        case cmdSaveAs: saveProjectAs(); break;
        case cmdPlayStop: togglePlayback(true); break;
        case cmdContinue: togglePlayback(false); break;
        case cmdSplit: split(); break;
        case cmdDelete: deleteSelection(); break;
        case cmdDeleteTime: deleteTime(); break;
        case cmdDuplicate: duplicate(); break;
        case cmdInsertSilence: insertSilence(); break;
        case cmdLoopSelection: loopSelection(); break;
        case cmdToggleLoop: edit.setLoopEnabled(!edit.getLoop().enabled); break;
        case cmdSelectAll: selectAll(); break;
        case cmdDeselect:
            if (trackLoader.isLoading())
                trackLoader.cancelAll(); // reported when the loads call back
            engine.stopPreview();
            editorState.clearClipSelection();
            editorState.setTimeSelection(std::nullopt);
            break;
        case cmdUndo: edit.undo(); break;
        case cmdRedo: edit.redo(); break;
        case cmdZoomIn: arrangement.zoomIn(); break;
        case cmdZoomOut: arrangement.zoomOut(); break;
        case cmdZoomFit: arrangement.zoomToFit(); break;
        case cmdToggleBrowser:
            // From another section, the view toggles go to Studio and show the panel.
            if (!(showStudio() && browserVisible))
                browserVisible = !browserVisible;
            resized();
            break;
        case cmdToggleDevices:
            // Shift-Tab: the clip detail view and the device view swap places (like Ableton).
            if (showStudio() && devicesVisible && !mixerVisible)
                break;
            if (devicesVisible && !mixerVisible)
            {
                devicesVisible = false;
                detailVisible = true;
            }
            else
            {
                devicesVisible = true;
                mixerVisible = false;
            }
            resized();
            break;
        case cmdToggleDetail:
            if (showStudio() && detailVisible && !mixerVisible && !devicesVisible)
                break;
            if (mixerVisible || devicesVisible)
            {
                mixerVisible = false; // switch the bottom panel back to the clip
                devicesVisible = false;
                detailVisible = true;
            }
            else
            {
                detailVisible = !detailVisible;
            }
            resized();
            break;
        case cmdToggleMixer:
            if (!(showStudio() && mixerVisible))
                mixerVisible = !mixerVisible;
            resized();
            break;
        case cmdOverviewFollows: setOverviewFollows(!overview.getFollowsView()); break;
        case cmdToggleOverview:
            if (showStudio() && overviewVisible)
                break;
            overviewVisible = !overviewVisible;
            settings.setBool(overviewVisibleKey, overviewVisible);
            resized();
            break;
        case cmdInsertTrack: insertTrack(); break;
        case cmdDeleteTrack: ui::deleteSelectedTracks(edit, editorState); break;
        case cmdToggleFollow: editorState.setFollowEnabled(!editorState.isFollowEnabled()); break;
        case cmdToggleMetronome: engine.setMetronomeEnabled(!engine.isMetronomeEnabled()); break;
        case cmdToggleQuantise:
            editorState.setQuantiseEnabled(!editorState.isQuantiseEnabled());
            statusBar.setMessage(editorState.isQuantiseEnabled() ? "Quantise on" : "Quantise off");
            break;
        case cmdWaveZoomIn: editorState.setWaveformZoom(editorState.getWaveformZoom() * 1.5f); break;
        case cmdWaveZoomOut: editorState.setWaveformZoom(editorState.getWaveformZoom() / 1.5f); break;
        case cmdWaveZoomReset: editorState.setWaveformZoom(1.0f); break;
        case cmdTrackFill: arrangement.fitTrackHeights(); break;
        case cmdSearch:
            showStudio();
            if (!browserVisible)
            {
                browserVisible = true;
                resized();
            }
            browser.focusSearch();
            break;
        default:
            if (info.commandID >= cmdSectionFirst && info.commandID <= cmdSectionLast)
            {
                if (const auto section = ui::sectionFromNumber(info.commandID - cmdSectionFirst + 1))
                    showSection(*section);
                break;
            }
            return false;
    }

    commandManager.commandStatusChanged();
    return true;
}

// --- menus ----------------------------------------------------------------------------------
juce::StringArray MainComponent::getMenuBarNames() { return {"File", "Edit", "Create", "View", "Transport"}; }

juce::PopupMenu MainComponent::getMenuForIndex(int index, const juce::String&)
{
    juce::PopupMenu m;
    auto add = [&](juce::CommandID id) { m.addCommandItem(&commandManager, id); };

    switch (index)
    {
        case 0:
            add(cmdOpen);
            m.addSeparator();
            add(cmdSave);
            add(cmdSaveAs);
            m.addSeparator();
            add(cmdExportAudio);
#if !JUCE_MAC
            m.addSeparator();
            add(cmdSettings);
            m.addSeparator();
            m.addCommandItem(&commandManager, juce::StandardApplicationCommandIDs::quit);
#endif
            break;
        case 1:
            add(cmdUndo);
            add(cmdRedo);
            m.addSeparator();
            add(cmdCut);
            add(cmdCopy);
            add(cmdPaste);
            m.addSeparator();
            add(cmdDetectTempo);
            m.addSeparator();
            add(cmdSplit);
            add(cmdDuplicate);
            add(cmdDelete);
            add(cmdDeleteTime);
            add(cmdInsertSilence);
            m.addSeparator();
            add(cmdSelectAll);
            add(cmdDeselect);
            add(cmdLoopSelection);
            m.addSeparator();
            add(cmdToggleQuantise);
            break;
        case 2:
            add(cmdInsertTrack);
            add(cmdDeleteTrack);
            break;
        case 3:
            for (int id = cmdSectionFirst; id <= cmdSectionLast; ++id)
                add(id);
            m.addSeparator();
            add(cmdToggleBrowser);
            add(cmdToggleDetail);
            add(cmdToggleDevices);
            add(cmdToggleMixer);
            add(cmdToggleOverview);
            add(cmdOverviewFollows);
            add(cmdSearch);
            m.addSeparator();
            add(cmdZoomIn);
            add(cmdZoomOut);
            add(cmdZoomFit);
            add(cmdToggleFollow);
            m.addSeparator();
            add(cmdWaveZoomIn);
            add(cmdWaveZoomOut);
            add(cmdWaveZoomReset);
            add(cmdTrackFill);
            break;
        case 4:
            add(cmdPlayStop);
            add(cmdContinue);
            add(cmdToggleLoop);
            add(cmdToggleMetronome);
            break;
        default: break;
    }
    return m;
}

// --- the warp hint ------------------------------------------------------------------------------
// Changing the tempo leaves unwarped clips at their own speed, so they drift off the grid. The first time
// that happens, suggest Warp (once ever), after the tempo settles so tap tempo and drags aren't interrupted.
void MainComponent::tempoChangedByUser(double oldBpm, double /*newBpm*/)
{
    if (settings.getBool(warpHintShownKey))
        return;
    if (!warpHintPending)
        tempoBeforeHint = oldBpm; // the tempo before the first change in this run of changes
    warpHintPending = true;
    lastTempoChangeMs = juce::Time::getMillisecondCounter();

    constexpr int settleMs = 1500;
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Timer::callAfterDelay(settleMs + 50,
                                [safe]
                                {
                                    if (safe == nullptr || !safe->warpHintPending)
                                        return;
                                    if (juce::Time::getMillisecondCounter() - safe->lastTempoChangeMs < settleMs)
                                        return; // a later change has its own timer
                                    safe->warpHintPending = false;
                                    safe->suggestWarp();
                                });
}

int MainComponent::countUnwarpedClips() const
{
    int count = 0;
    for (const auto& track : edit.getTracks())
        for (const auto& clip : track.clips)
            if (!clip.warp && clip.sourceBpm > 0.0)
                ++count;
    return count;
}

void MainComponent::suggestWarp()
{
    const auto unwarped = countUnwarpedClips();
    if (unwarped == 0 || settings.getBool(warpHintShownKey) ||
        juce::exactlyEqual(tempoBeforeHint, edit.getBeatGrid().getBpm()))
        return;
    settings.setBool(warpHintShownKey, true); // once ever

    enum Choice
    {
        notNow = 0,
        warpAll = 1
    };
    const auto clips = unwarped == 1 ? juce::String("1 clip isn't") : juce::String(unwarped) + " clips aren't";
    auto* window = new juce::AlertWindow(
        "Warp clips to the new tempo?",
        "You changed the tempo to " + juce::String(edit.getBeatGrid().getBpm(), 2) + " BPM, but " + clips +
            " warped, so they keep playing at their own speed and drift away from the grid.\n\n"
            "Warp stretches a clip to follow the project tempo. You can also turn it on for one clip in the "
            "Warp / Pitch box (the Clip tab at the bottom).",
        juce::MessageBoxIconType::QuestionIcon, this);
    window->addButton("Warp All Clips", warpAll, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Not Now", notNow, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true,
                            juce::ModalCallbackFunction::create(
                                [safe, oldBpm = tempoBeforeHint](int choice)
                                {
                                    if (safe != nullptr && choice == warpAll)
                                        safe->warpAllClips(oldBpm);
                                }),
                            true);
}

void MainComponent::warpAllClips(double oldBpm)
{
    // Warp at the old tempo, then go back to the new one, so each clip keeps its bars and beats from before
    // the change, as if it had been warped all along.
    const auto newBpm = edit.getBeatGrid().getBpm();
    std::vector<juce::Uuid> ids;
    for (const auto& track : edit.getTracks())
        for (const auto& clip : track.clips)
            if (!clip.warp && clip.sourceBpm > 0.0)
                ids.push_back(clip.id);
    if (ids.empty())
        return;

    edit.beginGesture("Warp All Clips");
    if (oldBpm > 0.0)
        edit.setBpm(oldBpm);
    for (const auto& id : ids)
        edit.setClipWarp(id, true);
    edit.setBpm(newBpm);
    edit.endGesture();
}

} // namespace gedit::app
