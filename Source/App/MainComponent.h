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

#include "Core/Jobs/JobQueue.h"
#include "DSP/Analysis/TrackAnalyser.h"
#include "Engine/AnalysisJob.h"
#include "Engine/AudioEngine.h"
#include "Engine/StemImporter.h"
#include "Engine/TrackLoader.h"
#include "IO/AppSettings.h"
#include "IO/AudioFormats.h"
#include "IO/ModelStore.h"
#include "IO/Project/ProjectSerialiser.h"
#include "IO/Project/RecoveryStore.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Arrangement/ArrangementView.h"
#include "UI/Browser/BrowserPanel.h"
#include "UI/ControlBar.h"
#include "UI/Detail/ClipDetailView.h"
#include "UI/Devices/DeviceView.h"
#include "UI/Export/ExportDialog.h"
#include "UI/LookAndFeel.h"
#include "UI/Master/MasterSection.h"
#include "UI/Mixer/MixerView.h"
#include "UI/Mixer/TrackMixControls.h"
#include "UI/Overview/OverviewHeader.h"
#include "UI/Overview/OverviewStrip.h"
#include "UI/Sections/SectionHost.h"
#include "UI/Settings/AudioDeviceSettings.h"
#include "UI/Settings/SettingsWindow.h"
#include "UI/SourceThumbnails.h"
#include "UI/StatusBar.h"
#include "UI/Stems/StemsPanel.h"
#include "UI/Stems/StemsSetupWizard.h"
// Restoration (MainComponentRestore.cpp).
#include "Engine/RestoreAudition.h"
#include "Engine/RestoreJob.h"
#include "UI/Detail/DetailTabBar.h"
#include "UI/Restore/RestoreOverviewPanel.h"
#include "UI/Restore/RestoreRegions.h"
#include "UI/Restore/RestoreView.h"

#include <map>
#include <optional>
#include <vector>

namespace gedit::app
{

/** The main window's content: control bar on top, status bar at the bottom and the current
    section in between. The Studio section has the browser on the left, the overview and the
    arrangement in the middle and the clip detail view or the mixer below it; the other sections
    are shown by the section host. Owns the model and the engine, and routes every keyboard
    shortcut / menu command. */
class MainComponent : public juce::Component,
                      public juce::ApplicationCommandTarget,
                      public juce::MenuBarModel,
                      public juce::DragAndDropContainer,
                      private model::Edit::Listener,
                      private core::JobQueue::Listener,
                      private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** Open a file: a .gedit project (asks to save unsaved changes first), or an audio file - as a
        new edit into an empty arrangement, otherwise as a new track at the end. */
    void loadFile(const juce::File& file);

    /** Dev aid for snapshots: run the commands with these short names (e.g. "Mixer"), in order.
        "Go To <seconds>" moves the insert marker and playhead there instead. */
    void invokeCommandsNamed(const juce::StringArray& names);

    /** Open the Settings window on page `pageId` ("general", "audio", ...); empty shows the page last
        shown. Message thread. */
    void showSettings(const juce::String& pageId = {});

    /** Ask to save unsaved changes, then call `proceed` unless the user cancels. Message thread. */
    void confirmDiscardChanges(std::function<void()> proceed);

    // ApplicationCommandTarget
    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>&) override;
    void getCommandInfo(juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform(const InvocationInfo&) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int index, const juce::String& name) override;
    void menuItemSelected(int, int) override {}

    std::function<void(const juce::String&)> onTitleChanged;

private:
    enum CommandIDs
    {
        cmdOpen = 0x2000,
        cmdSave,
        cmdSaveAs,
        cmdExportAudio,
        cmdDetectTempo,
        cmdCut,
        cmdCopy,
        cmdPaste,
        cmdPlayStop,
        cmdContinue,
        cmdSplit,
        cmdDelete,
        cmdDeleteTime,
        cmdDuplicate,
        cmdInsertSilence,
        cmdLoopSelection,
        cmdToggleLoop,
        cmdSelectAll,
        cmdDeselect,
        cmdUndo,
        cmdRedo,
        cmdZoomIn,
        cmdZoomOut,
        cmdZoomFit,
        cmdToggleBrowser,
        cmdToggleDetail,
        cmdToggleFollow,
        cmdToggleMetronome,
        cmdSearch,
        cmdWaveZoomIn,
        cmdWaveZoomOut,
        cmdWaveZoomReset,
        cmdTrackFill,
        cmdToggleQuantise,
        cmdInsertTrack,
        cmdDeleteTrack,
        cmdToggleMixer,
        cmdToggleDevices,
        cmdToggleOverview,
        cmdOverviewFollows,
        cmdSettings,
        cmdSectionFirst, // one command per section, in switcher order: Studio, Stems, ... Export
        cmdSectionLast = cmdSectionFirst + ui::numSections - 1,
    };

    /** Show a section (Studio, Stems, ...) and remember it for the next launch. Playback,
        selection and every panel's state carry on; only what's visible changes. */
    void showSection(ui::Section section);
    /** Switch to Studio for a command that acts on its panels. True if it wasn't showing. */
    bool showStudio();
    /** Lay out the Studio section's panels inside studioPanel. */
    void layoutStudio();

    void editChanged() override;
    void jobQueueChanged(core::JobQueue&) override;
    void showExportDialog();
    /** After the user changes the tempo: once ever, if some clips aren't warped (so they won't follow it),
        suggest warping them. Waits for the tempo to settle (tap tempo, drags). */
    void tempoChangedByUser(double oldBpm, double newBpm);
    void suggestWarp();
    /** Turn on Warp for every clip that can warp, as if it had been on before the tempo went from oldBpm to
        the current tempo: one undo step. */
    void warpAllClips(double oldBpm);
    int countUnwarpedClips() const;
    double tempoBeforeHint = 0.0;
    bool warpHintPending = false;
    juce::uint32 lastTempoChangeMs = 0;
    static constexpr const char* warpHintShownKey = "hints.warpOnTempoChangeShown";

    /** Analyse a source in the background. With `applyGrid`, the detected tempo and bar 1 become the
        source's grid (for the first source, the project grid; one undo step) unless the user changes
        it first. */
    void analyseSource(const juce::Uuid& sourceId, bool applyGrid);
    void analysisFinished(const juce::Uuid& sourceId, const juce::File& file,
                          const dsp::analysis::TrackAnalysis& analysis, bool applyGrid,
                          const model::BeatGrid& gridWhenStarted);
    /** Detect a source's beats and transients for warp markers (issue #34) in the background and store
        them in the editor state; nothing in the document changes. */
    void detectSourceBeats(const juce::Uuid& sourceId);
    /** The source's own tempo and bar 1 (the project grid for the first source). */
    model::BeatGrid getSourceGrid(const model::Source&) const;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    void openFileChooser();
    /** Start a new edit from the first file and add the rest as tracks, decoding in the
        background (see audioFilesLoaded). */
    void loadAudioFiles(const juce::Array<juce::File>& files);
    /** Add each file as a new track, the first at `insertIndex` (default: the end), bar 1 at
        `downbeatAtBeats` if given. With `intoTrack` (an empty track) the first file goes onto that
        track instead and the rest below it. The files decode in the background; then they are added
        as one undo step and the tracks are selected and analysed. */
    void addAudioTracks(const juce::Array<juce::File>& files, std::optional<int> insertIndex,
                        std::optional<double> downbeatAtBeats, std::optional<juce::Uuid> intoTrack = std::nullopt);
    /** A background load has been applied (or failed, or was cancelled): report it, select and
        analyse the new tracks. */
    void audioFilesLoaded(const engine::TrackLoader::Outcome& outcome);
    void filesDroppedOnArrangement(const juce::Array<juce::File>& files, int insertIndex,
                                   std::optional<juce::Uuid> intoTrack, double beat);
    void insertTrack();
    /** Put separated stems below `trackId`, lined up with its clips (one undo step): the files are
        decoded in the background, then added with model::Edit::addTracksMirroring. Each pair is the
        stem's track name and its file. */
    void importStems(const juce::Uuid& trackId, std::vector<std::pair<juce::String, juce::File>> stemFiles);
    /** The Stems panel asked for a separation of the track it shows. */
    void separateStems(const ui::StemSeparationRequest& request);
    /** Separate `trackId`'s audio (its first clip's file) into `stems` with `quality`, then put the stems
        below it (importStems). The one path behind the Stems panel's Separate and the arrangement's
        right-click "Separate Stems". Does nothing while a separation runs; if `quality`'s models
        aren't installed, shows the track in the Stems section with the setup wizard instead and
        returns false. Progress shows in the Stems panel and the status bar. */
    bool separateTrack(const juce::Uuid& trackId, ai::StemQuality quality, std::vector<ai::Stem> stems);
    /** Stop the running separation, or the adding of its stems. */
    void cancelStemSeparation();
    /** Play stem `stem` of the Stems panel's live preview from `startSample`, through the engine's
        preview player (read ahead off the audio thread). Returns false if nothing plays. */
    bool auditionStem(size_t stem, juce::int64 startSample);
    /** Stop the stem audition, if it is still what the preview player is playing. */
    void stopStemAudition();
    /** stopStemAudition(), and the preview rows' buttons go back to play (separation ended). */
    void endStemAudition();
    /** Fill stemMenuActions (the arrangement's right-click "Separate Stems"). */
    void setUpStemMenuActions();
    /** Show the selected track (or the first) in the Stems panel. */
    void updateStemsPanel();
    /** Show the stems setup wizard over the Stems panel, on `step` unless a model install is running
        (then it stays on the download). */
    void showStemsWizard(ui::StemsSetupWizard::Step step, std::optional<ai::StemQuality> quality = {});
    /** Download `quality`'s models for the wizard (engine::ModelInstallJob). */
    void installStemModels(ai::StemQuality quality);
    /** True if every model `quality` needs is installed. */
    bool areStemModelsInstalled(ai::StemQuality quality) const;
    // --- restoration (MainComponentRestore.cpp) ---------------------------------------------------
    /** What the Studio's bottom panel shows under its tab bar (the mixer replaces the whole panel). */
    enum class BottomView
    {
        clip,
        restore
    };
    /** Wire up the Restore view, the Restore section, the menus' restore items and the markers. */
    void setUpRestore();
    /** Lay out the bottom panel (when it shows the clip detail side, not the mixer): the tab bar and
        the chosen view. */
    void layoutBottomPanel(juce::Rectangle<int> area);
    /** Show `view` in the bottom panel (and the panel, if hidden) and remember it. */
    void showBottomView(BottomView view);
    /** Open the bottom Restore view on `trackId` (the track menus' "Restore..."). */
    void showRestoreFor(const juce::Uuid& trackId);
    /** The track the Restore view works on: the focused clip's, else the selected one, or the first
        with audio. */
    const model::Track* getRestoreTrack() const;
    /** Show the Restore view's track, its assessment and state; analyse it if the view is showing
        and it hasn't been. Also refreshes the Restore section's rows. */
    void updateRestoreView();
    void updateRestoreOverview();
    /** Analyse `file` (an original source's) in the background, unless it is being analysed. */
    void analyseForRestore(const juce::File& file);
    /** Render the A/B preview of the Restore view's settings: the time selection on the track, or
        10 s around the playhead. */
    void previewRestoration();
    bool auditionRestoration(engine::RestoreVersion version);
    void stopRestoreAudition();
    /** Restore `trackId`'s audio (its original) with `settings`, then swap its clips to the restored
        file (one undo step). `onDone(true)` when it has been swapped. */
    void restoreTrack(const juce::Uuid& trackId, const dsp::RestorationSettings& settings,
                      std::function<void(bool)> onDone = {});
    void cancelRestore();
    /** A restore ended: the view and status say so (`message`), and its onDone hears `swapped`. */
    void finishRestore(bool swapped, const juce::String& message, bool isError);
    /** The preview no longer matches the settings (or track): stop it and drop it. */
    void dropRestorePreview();
    /** Play the restored (true) or original version of `trackId`'s audio. */
    void useRestoredVersion(const juce::Uuid& trackId, bool restored);
    /** The Restore section's batches: analyse every unanalysed track, or restore every track in Auto. */
    void analyseAllForRestore();
    void restoreAll();
    void restoreNextInBatch();

    /** Name for the title bar and prompts: the first source's file name. */
    juce::String getEditName() const;
    void openProject(const juce::File& file);
    void openLoadedProject(const juce::File& file, model::Edit::ProjectState project,
                           const io::ProjectLoadReport& report, bool markChanged);
    void relinkThenApply(const juce::File& file, model::Edit::ProjectState project,
                         juce::Array<io::MissingSource> missing, bool markChanged);
    void applyProject(const juce::File& file, model::Edit::ProjectState project, bool markChanged);

    void autosave();
    void offerRecovery();
    void recoverFrom(const io::RecoveryStore::Orphan& orphan);
    void resetViewAfterLoad();

    /** Save to the current project file, or ask for one. `onSaved` runs only if the save succeeded. */
    void saveProject(std::function<void()> onSaved = {});
    void saveProjectAs(std::function<void()> onSaved = {});
    bool writeProject(const juce::File& file);
    bool hasUnsavedChanges() const;
    void play(bool fromInsertMarker);
    void stop();
    void togglePlayback(bool fromInsertMarker);

    /** The time selection if there is one, otherwise the span of the selected clips. */
    std::optional<model::BeatRange> getActionRange() const;
    /** The tracks an edit command acts on: the selected tracks and those holding selected clips, or
        every track when nothing is selected. */
    juce::Array<juce::Uuid> getActionTracks() const;

    void split();
    void deleteSelection();
    bool copySelection();
    void cutSelection();
    void pasteClipboard();
    void deleteTime();
    void duplicate();
    void insertSilence();
    void loopSelection();
    void selectAll();

    void updateTitle();

    model::Edit edit;
    model::EditorState editorState;
    io::AppSettings settings;
    io::AudioFormats audioFormats;
    /** Tempo, grid and key results of files analysed before; outlives the job queues that use it. */
    const io::AnalysisCache analysisCache;
    engine::AudioEngine engine{edit, audioFormats};
    /** Reopens the audio device chosen in Settings > Audio, and saves every change to it. */
    ui::AudioDeviceSettings audioDeviceSettings{engine.getDeviceManager(), settings};
    ui::SourceThumbnails thumbnails{engine};

    ui::GEditLookAndFeel lookAndFeel;
    juce::ApplicationCommandManager commandManager;
    juce::TooltipWindow tooltipWindow{nullptr, 600};

    /** What the arrangement's right-click menus call for "Separate Stems". Declared before the
        arrangement, which keeps a pointer to it, so it outlives it. */
    ui::StemMenuActions stemMenuActions;
    /** The restoration analysis's problem regions, marked on clips. Outlives the views that show them. */
    ui::RestoreRegions restoreRegions;
    ui::ControlBar controlBar{edit, editorState, engine};
    ui::BrowserPanel browser{engine, settings, thumbnails};
    ui::ArrangementView arrangement{edit, editorState, engine, thumbnails};
    ui::ClipDetailView detail{edit, editorState, engine, thumbnails};
    ui::MixerView mixer{edit, editorState, engine};
    ui::DeviceView devices{edit, editorState, engine};
    ui::OverviewStrip overview{edit, editorState, engine};
    ui::OverviewHeader overviewHeader{edit, engine};
    ui::StatusBar statusBar;
    ui::StemsPanel stemsPanel;
    /** Shown over stemsPanel (StemsPanel::setOverlay) until the models for the chosen quality are in. */
    ui::StemsSetupWizard stemsWizard;
    io::ModelStore modelStore; // the default models folder

    /** The bottom panel's "Clip | Restore" bar, and the Restore view beside the clip detail. */
    ui::DetailTabBar detailTabs;
    ui::RestoreView restoreView;
    /** The Restore section: every track at a glance, and batches. */
    ui::RestoreOverviewPanel restoreOverview;
    BottomView bottomView = BottomView::clip;
    static constexpr const char* bottomViewKey = "view.bottomPanel";

    /** The Studio section: holds the browser, overview, arrangement, clip detail and mixer, laid
        out by layoutStudio(). */
    class StudioPanel;
    std::unique_ptr<StudioPanel> studioPanel;
    /** The Studio panel as a plain component (StudioPanel is only complete in MainComponent.cpp). */
    juce::Component& getStudioPanelComponent() noexcept;
    /** Everything between the control bar and the status bar: one panel per section. */
    ui::SectionHost sections;
    static constexpr const char* sectionKey = "view.section";
    /** The Stems panel's quality: "fast", "balanced" or "ultra" (ai::getStemQualityId()). */
    static constexpr const char* stemQualityKey = "stems.quality";
    /** The Rubber Band engine for warped and transposed clips during playback: "finer" (R3, the default)
        or "faster" (R2, for a busy CPU). See AudioEngine::setPlaybackStretchEngine. */
    static constexpr const char* stretchEngineKey = "playback.stretchEngine";

    /** Drag handles between panels. */
    class Divider;
    std::unique_ptr<Divider> browserDivider, detailDivider, overviewDivider;

    /** The bottom panel shows the mixer while mixerVisible, otherwise the clip detail view if
        detailVisible. Each keeps its own height. */
    bool browserVisible = true, detailVisible = true, mixerVisible = false;
    /** The bottom panel shows the device view (the selected track's or the master's devices) in place of
        the clip detail view; Shift-Tab switches between them. */
    bool devicesVisible = false;
    /** Show the device view in the bottom panel (e.g. after clicking the master strip). */
    void showDevices();
    /** The overview strip across the top; saved in the settings. */
    bool overviewVisible = true;
    static constexpr const char* overviewVisibleKey = "view.overviewVisible";
    /** The overview strip's height, dragged from the divider below it; saved in the settings. */
    int overviewHeight = ui::theme::overviewHeight;
    static constexpr const char* overviewHeightKey = "view.overviewHeight";
    /** Whether the overview follows the arrangement's zoom (the default; otherwise it shows the
        whole mix). */
    static constexpr const char* overviewFollowsKey = "view.overviewFollowsArrangement";
    void setOverviewFollows(bool follow);
    static constexpr int overviewMinimumHeight = 32;
    int browserWidth = 260, detailHeight = 165, mixerHeight = ui::MixerView::preferredHeight;
    int devicesHeight = ui::theme::deviceViewPreferredHeight;
    int panelSizeAtDragStart = 0;

    std::unique_ptr<juce::FileChooser> fileChooser;

    model::ClipboardContent clipboard;
    juce::String lastTitle;
    juce::File projectFile;               // empty until saved or opened
    model::Edit::ProjectState savedState; // what's on disk (or what was loaded), to detect changes

    /** Every N seconds (0 = off), from Settings > General. */
    void setAutosaveInterval(int seconds);
    io::RecoveryStore recovery; // its file is deleted on a normal exit
    model::Edit::ProjectState lastAutosave;
    juce::TimedCallback autosaveTimer{[this] { autosave(); }};

    static constexpr double minimumTempoConfidence = 0.2; ///< below this, detection doesn't touch the grid
    static constexpr double minimumKeyConfidence = 0.15;  ///< below this, the key isn't shown

    // Declared last so it's destroyed first: jobs may use anything above.
    core::JobQueue jobQueue{1};
    /** The Master section (mastering assistant); after jobQueue, which its analysis runs on, so it goes
        first and can cancel it. */
    ui::MasterSection masterSection{edit, engine, jobQueue};
    juce::Component::SafePointer<juce::DialogWindow> exportWindow;
    /** Created the first time it's opened; closing it only hides it. */
    std::unique_ptr<ui::SettingsWindow> settingsWindow;
    core::JobQueue::JobId analysisJob = 0;
    /** Decoding of dropped and opened audio files has its own queue, so a long analysis on the one
        above never holds up a drop, and several dropped files decode side by side. */
    core::JobQueue decodeQueue{2};
    engine::TrackLoader trackLoader{engine, edit, decodeQueue};   // destroyed before decodeQueue
    engine::StemImporter stemImporter{engine, edit, decodeQueue}; // destroyed before decodeQueue
    /** The separation running for the Stems panel (0: none), and the track it is for. */
    core::JobQueue::JobId stemJob = 0;
    juce::Uuid stemTrack;
    /** The preview player's serial (AudioEngine::getPreviewSerial) while it plays a stem audition;
        0: none. */
    juce::uint32 stemAuditionSerial = 0;
    /** The model download running for the stems wizard (0: none). */
    core::JobQueue::JobId modelInstallJob = 0;
    /** A right-click separation waiting for the setup wizard to install its models: it starts when the
        wizard finishes (with the quality picked there), and is dropped if the wizard is dismissed. */
    struct PendingSeparation
    {
        juce::Uuid trackId;
        std::vector<ai::Stem> stems;
    };
    std::optional<PendingSeparation> pendingSeparation;

    // --- restoration state ---
    /** Assessments by file (the original's), for the Restore view, the badges and the markers. */
    std::map<juce::String, dsp::QualityReport> restoreReports;
    /** Assessments running, by file. */
    std::map<juce::String, core::JobQueue::JobId> restoreAssessments;
    /** The restore (and then the decode of its file) running (0: none), and the source it is for. */
    core::JobQueue::JobId restoreJob = 0, restoreDecodeJob = 0;
    juce::Uuid restoreSource;
    std::function<void(bool)> restoreDone;
    /** The A/B preview rendering (0: none), what it rendered, and the switch its auditions share. */
    core::JobQueue::JobId restorePreviewJob = 0;
    std::shared_ptr<const engine::RestorePreviewAudio> restorePreview;
    engine::RestoreAudition::Switch restoreSwitch =
        engine::RestoreAudition::makeSwitch(engine::RestoreVersion::restored);
    /** The preview player's serial while it plays a restore audition; 0: none. */
    juce::uint32 restoreAuditionSerial = 0;
    /** Tracks still to do in a Restore All, and whether the batch only analyses. */
    std::vector<juce::Uuid> restoreBatch;
    bool restoreBatchRunning = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};

} // namespace gedit::app
