/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

// MainComponent's restoration: the bottom panel's Restore view (and its "Clip | Restore" tabs), the
// Restore section's overview and batches, the restore items in the track and clip menus, and the
// problem-region markers on clips. Kept apart from MainComponent.cpp so that file only gains a few
// calls.

#include "MainComponent.h"

#include "Engine/DecodeJob.h"
#include "Engine/RestoreAssessmentJob.h"
#include "Engine/RestorePreviewJob.h"
#include "UI/Theme.h"

#include <memory>
#include <utility>

namespace gedit::app
{

namespace
{
constexpr int clipTab = 0, restoreTab = 1;
constexpr double previewLengthSeconds = 10.0, previewLeadSeconds = 2.0;
constexpr double minPreviewSeconds = 1.0, maxPreviewSeconds = 30.0;

/** The original source a track's audio comes from (its first clip's), or nullptr. */
const model::Source* originalSourceOf(const model::Edit& edit, const model::Track& track)
{
    return track.clips.empty() ? nullptr : edit.findOriginalSource(track.clips.front().sourceId);
}

ui::RestoreRegions::Regions regionsOf(const dsp::QualityReport& report)
{
    ui::RestoreRegions::Regions regions;
    regions.reserve(report.problemRegions.size());
    for (const auto& [from, to] : report.problemRegions)
        regions.emplace_back(static_cast<float>(from), static_cast<float>(to));
    return regions;
}
} // namespace

// --- set-up -------------------------------------------------------------------------------------
void MainComponent::setUpRestore()
{
    // The bottom panel's tabs. Adding a view later (e.g. devices) is another addTab and BottomView.
    detailTabs.addTab("Clip", "The focused clip: its settings and its waveform.");
    detailTabs.addTab("Restore", "Restore the track's audio: analyse it, then fix clicks, crackle, hiss, hum and "
                                 "clipping, comparing before and after.");
    detailTabs.onTabChosen = [this](int index)
    {
        const auto view = index == restoreTab ? BottomView::restore : BottomView::clip;
        if (view != bottomView)
            showBottomView(view);
    };
    bottomView = settings.getString(bottomViewKey, "clip") == "restore" ? BottomView::restore : BottomView::clip;
    detailTabs.setCurrentTab(bottomView == BottomView::restore ? restoreTab : clipTab);
    getStudioPanelComponent().addAndMakeVisible(detailTabs);
    getStudioPanelComponent().addChildComponent(restoreView);

    // Problem regions on the clips, in the arrangement and the sample editor.
    arrangement.setRestoreRegions(&restoreRegions);
    detail.setRestoreRegions(&restoreRegions);

    // The Restore view's controls.
    restoreView.onAnalyse = [this]
    {
        if (const auto& info = restoreView.getTrack())
            analyseForRestore(info->file);
    };
    restoreView.onPreview = [this] { previewRestoration(); };
    restoreView.onAudition = [this](engine::RestoreVersion version) { auditionRestoration(version); };
    restoreView.onStopAudition = [this] { stopRestoreAudition(); };
    restoreView.onSettingsChanged = [this] { dropRestorePreview(); };
    restoreView.onRestore = [this]
    {
        if (const auto& info = restoreView.getTrack())
            restoreTrack(info->trackId, restoreView.getSettings());
    };
    restoreView.onCancel = [this] { cancelRestore(); };
    restoreView.onUseRestored = [this](bool restored)
    {
        if (const auto& info = restoreView.getTrack())
            useRestoredVersion(info->trackId, restored);
    };

    // Right-click on a track or clip: "Restore...", "Use Original" / "Use Restored".
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    stemMenuActions.showRestore = [safe](const juce::Uuid& trackId)
    {
        if (safe != nullptr)
            safe->showRestoreFor(trackId);
    };
    stemMenuActions.getRestoredState = [safe](const juce::Uuid& trackId) -> std::optional<bool>
    {
        if (safe == nullptr)
            return std::nullopt;
        const auto* track = safe->edit.findTrack(trackId);
        const auto* original = track != nullptr ? originalSourceOf(safe->edit, *track) : nullptr;
        if (original == nullptr || safe->edit.findRestoredSource(original->id) == nullptr)
            return std::nullopt;
        return safe->edit.isUsingRestored(original->id);
    };
    stemMenuActions.useRestored = [safe](const juce::Uuid& trackId, bool restored)
    {
        if (safe != nullptr)
            safe->useRestoredVersion(trackId, restored);
    };

    // The Restore section: the overview and its batches.
    sections.setPanel(ui::Section::restore, restoreOverview);
    restoreOverview.onOpenTrack = [this](const juce::Uuid& trackId) { showRestoreFor(trackId); };
    restoreOverview.onAnalyseAll = [this] { analyseAllForRestore(); };
    restoreOverview.onRestoreAll = [this] { restoreAll(); };
    restoreOverview.onCancel = [this]
    {
        restoreBatch.clear();
        restoreBatchRunning = false;
        cancelRestore();
        for (const auto& [file, job] : restoreAssessments)
            decodeQueue.cancel(job);
        updateRestoreOverview();
    };

    updateRestoreView();
}

// --- the bottom panel ---------------------------------------------------------------------------
void MainComponent::layoutBottomPanel(juce::Rectangle<int> area)
{
    const auto shown = !area.isEmpty();
    detailTabs.setVisible(shown);
    detail.setVisible(shown && bottomView == BottomView::clip);
    restoreView.setVisible(shown && bottomView == BottomView::restore);
    if (!shown)
        return;
    detailTabs.setBounds(area.removeFromTop(ui::theme::detailTabHeight));
    (bottomView == BottomView::restore ? static_cast<juce::Component&>(restoreView) : detail).setBounds(area);
}

void MainComponent::showBottomView(BottomView view)
{
    if (view != BottomView::restore)
        stopRestoreAudition();
    bottomView = view;
    settings.setString(bottomViewKey, view == BottomView::restore ? "restore" : "clip");
    detailTabs.setCurrentTab(view == BottomView::restore ? restoreTab : clipTab);
    mixerVisible = false; // the mixer takes the whole bottom panel: the tabs come back in its place
    detailVisible = true;
    resized();
    commandManager.commandStatusChanged();
    updateRestoreView();
}

void MainComponent::showRestoreFor(const juce::Uuid& trackId)
{
    const auto* track = edit.findTrack(trackId);
    if (track == nullptr)
        return;
    // The Restore view follows the focused clip, else the selected track: make it this track.
    if (const auto focused = editorState.getFocusedClip(); focused.has_value())
        if (const auto* owner = edit.findTrackOfClip(*focused); owner == nullptr || owner->id != trackId)
            editorState.clearClipSelection();
    editorState.selectTrack(trackId);
    showStudio();
    showBottomView(BottomView::restore);
}

// --- the Restore view ---------------------------------------------------------------------------
const model::Track* MainComponent::getRestoreTrack() const
{
    if (const auto focused = editorState.getFocusedClip())
        if (const auto* track = edit.findTrackOfClip(*focused); track != nullptr && !track->clips.empty())
            return track;
    if (const auto selected = editorState.getSelectedTrack())
        if (const auto* track = edit.findTrack(*selected); track != nullptr && !track->clips.empty())
            return track;
    for (const auto& track : edit.getTracks())
        if (!track.clips.empty())
            return &track;
    return nullptr;
}

void MainComponent::updateRestoreView()
{
    std::optional<ui::RestoreView::TrackInfo> info;
    if (const auto* track = getRestoreTrack())
        if (const auto* original = originalSourceOf(edit, *track))
            info = ui::RestoreView::TrackInfo{track->id,
                                              track->name,
                                              track->colour,
                                              original->id,
                                              original->file,
                                              edit.findRestoredSource(original->id) != nullptr,
                                              edit.isUsingRestored(original->id)};

    const auto& shown = restoreView.getTrack();
    const auto newFile = info.has_value() != shown.has_value() || (info && shown && info->file != shown->file);
    if (newFile)
    {
        dropRestorePreview();
        restoreView.setTrack(info);
        if (info)
        {
            const auto key = info->file.getFullPathName();
            const auto report = restoreReports.find(key);
            restoreView.setAssessment(report != restoreReports.end() ? std::optional(report->second) : std::nullopt);
            restoreView.setAnalysing(restoreAssessments.count(key) > 0);
        }
    }
    else
    {
        restoreView.setTrack(info); // name, colour or version may have changed
    }

    if (info)
    {
        const auto busyHere = (restoreJob != 0 || restoreDecodeJob != 0) && restoreSource == info->sourceId;
        restoreView.setBusy(busyHere);
        // Showing a track that hasn't been analysed analyses it: the view is about what it found.
        if (bottomView == BottomView::restore && restoreView.isShowing() && !restoreView.hasAssessment() &&
            !restoreView.isAnalysing())
            analyseForRestore(info->file);
    }
    updateRestoreOverview();
}

void MainComponent::updateRestoreOverview()
{
    std::vector<ui::RestoreOverviewPanel::Row> rows;
    for (const auto& track : edit.getTracks())
    {
        const auto* original = originalSourceOf(edit, track);
        if (original == nullptr)
            continue;
        ui::RestoreOverviewPanel::Row row;
        row.trackId = track.id;
        row.name = track.name;
        row.colour = track.colour;
        row.fileName = original->file.getFileName();
        const auto key = original->file.getFullPathName();
        if (const auto it = restoreReports.find(key); it != restoreReports.end())
        {
            row.score = it->second.overallScore;
            row.sourceGuess = it->second.sourceGuess;
        }
        row.analysing = restoreAssessments.count(key) > 0;
        row.hasRestored = edit.findRestoredSource(original->id) != nullptr;
        row.usingRestored = edit.isUsingRestored(original->id);
        rows.push_back(std::move(row));
    }
    restoreOverview.setRows(std::move(rows));

    if (restoreBatchRunning)
        restoreOverview.setBusy(true, "Restoring" + juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6 ")) +
                                          juce::String(static_cast<int>(restoreBatch.size()) + 1) + " to go");
    else if (!restoreAssessments.empty())
        restoreOverview.setBusy(true, "Analysing " + juce::String(static_cast<int>(restoreAssessments.size())) +
                                          (restoreAssessments.size() == 1 ? " file" : " files") +
                                          juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6")));
    else
        restoreOverview.setBusy(false);
}

// --- analysis -----------------------------------------------------------------------------------
void MainComponent::analyseForRestore(const juce::File& file)
{
    const auto key = file.getFullPathName();
    if (restoreAssessments.count(key) > 0)
        return;

    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    const auto isShown = [safe, key]
    {
        const auto& info = safe->restoreView.getTrack();
        return info.has_value() && info->file.getFullPathName() == key;
    };
    auto job = std::make_unique<engine::RestoreAssessmentJob>(
        file,
        [safe, key, isShown](engine::RestoreAssessmentResult finished)
        {
            if (safe == nullptr)
                return;
            auto& self = *safe;
            self.restoreAssessments.erase(key);
            const auto ok = finished.result.wasOk();
            if (ok)
            {
                self.restoreRegions.set(finished.audioFile, regionsOf(finished.report));
                self.restoreReports[key] = finished.report;
                self.arrangement.repaint();
                self.detail.repaint();
            }
            else if (!core::Job::isCancelledResult(finished.result))
            {
                self.statusBar.setMessage("Couldn't analyse " + finished.audioFile.getFileName() + ": " +
                                          finished.result.getErrorMessage());
            }
            if (isShown())
            {
                self.restoreView.setAnalysing(false);
                if (ok)
                    self.restoreView.setAssessment(finished.report);
            }
            self.updateRestoreOverview();
        });
    restoreAssessments[key] =
        decodeQueue.add(std::move(job), {},
                        [safe, isShown](double progress, const juce::String&)
                        {
                            if (safe != nullptr && isShown())
                                safe->restoreView.setAnalysing(true, static_cast<float>(progress));
                        });
    if (isShown())
        restoreView.setAnalysing(true);
    updateRestoreOverview();
}

// --- A/B preview --------------------------------------------------------------------------------
void MainComponent::dropRestorePreview()
{
    stopRestoreAudition();
    if (restorePreviewJob != 0)
        decodeQueue.cancel(restorePreviewJob);
    restorePreviewJob = 0;
    restorePreview.reset();
    restoreView.setPreview(ui::RestoreView::PreviewState::none);
}

void MainComponent::previewRestoration()
{
    const auto& info = restoreView.getTrack();
    const auto* track = info ? edit.findTrack(info->trackId) : nullptr;
    if (track == nullptr || track->clips.empty())
        return;

    // The region: the time selection, else around the playhead; in the file's seconds through the
    // clip under it (both versions of the audio line up sample for sample).
    const auto& selection = editorState.getTimeSelection();
    const auto useSelection = selection.has_value() && !selection->isEmpty();
    const auto beat = useSelection ? selection->start : engine.getPositionBeats();
    const model::Clip* clip = &track->clips.front();
    for (const auto& c : track->clips)
    {
        const auto seconds = edit.clipBeatToSourceSeconds(c, beat);
        if (seconds >= c.sourceStartSeconds && seconds < c.sourceEndSeconds)
        {
            clip = &c;
            break;
        }
    }
    auto start = edit.clipBeatToSourceSeconds(*clip, beat);
    auto length = previewLengthSeconds;
    if (useSelection)
        length = juce::jlimit(minPreviewSeconds, maxPreviewSeconds,
                              edit.clipBeatToSourceSeconds(*clip, selection->end) - start);
    else
        start -= previewLeadSeconds;
    start = juce::jmax(0.0, start);

    dropRestorePreview();
    engine::RestorePreviewRequest request;
    request.audioFile = info->file;
    request.startSeconds = start;
    request.lengthSeconds = length;
    request.settings = restoreView.getSettings();
    request.withDifference = true;

    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    const auto jobId = std::make_shared<core::JobQueue::JobId>(0);
    auto job = std::make_unique<engine::RestorePreviewJob>(
        std::move(request),
        [safe, jobId](engine::RestorePreviewResult finished)
        {
            // Only the latest preview counts; one dropped meanwhile was cancelled.
            if (safe == nullptr || *jobId != safe->restorePreviewJob || core::Job::isCancelledResult(finished.result))
                return;
            auto& self = *safe;
            self.restorePreviewJob = 0;
            if (!finished.result.wasOk() || finished.audio == nullptr)
            {
                self.restoreView.setPreview(ui::RestoreView::PreviewState::none);
                self.restoreView.setStatus("Couldn't render the preview: " + finished.result.getErrorMessage(), true);
                return;
            }
            self.restorePreview = finished.audio;
            self.restoreView.setPreview(ui::RestoreView::PreviewState::ready, finished.audio->startSeconds,
                                        finished.audio->getLengthSeconds(), finished.audio->levelMatchDb);
            self.auditionRestoration(engine::RestoreVersion::restored); // straight to the result
        });
    restorePreviewJob = decodeQueue.add(std::move(job));
    *jobId = restorePreviewJob;
    restoreView.setPreview(ui::RestoreView::PreviewState::rendering);
}

bool MainComponent::auditionRestoration(engine::RestoreVersion version)
{
    if (restorePreview == nullptr || restorePreview->sampleRate <= 0.0)
        return false;
    engine::RestoreAudition::setVersion(restoreSwitch, version);
    // Already looping: the switch changes what it plays, in place, without a restart.
    const auto playing =
        restoreAuditionSerial != 0 && engine.isPreviewing() && engine.getPreviewSerial() == restoreAuditionSerial;
    if (!playing)
    {
        auto source = std::make_unique<engine::RestoreAudition>(restorePreview, restoreSwitch);
        if (!engine.previewSource(std::move(source), restorePreview->sampleRate))
        {
            restoreAuditionSerial = 0;
            restoreView.setAuditioning(std::nullopt);
            return false;
        }
        restoreAuditionSerial = engine.getPreviewSerial();
    }
    restoreView.setAuditioning(version);
    return true;
}

void MainComponent::stopRestoreAudition()
{
    if (restoreAuditionSerial != 0 && engine.isPreviewing() && engine.getPreviewSerial() == restoreAuditionSerial)
        engine.stopPreview();
    restoreAuditionSerial = 0;
    restoreView.setAuditioning(std::nullopt);
}

// --- restoring ----------------------------------------------------------------------------------
void MainComponent::restoreTrack(const juce::Uuid& trackId, const dsp::RestorationSettings& restoration,
                                 std::function<void(bool)> onDone)
{
    const auto* track = edit.findTrack(trackId);
    const auto* original = track != nullptr ? originalSourceOf(edit, *track) : nullptr;
    if (original == nullptr || restoreJob != 0 || restoreDecodeJob != 0)
    {
        if (onDone)
            onDone(false);
        return;
    }

    stopRestoreAudition();
    restoreSource = original->id;
    restoreDone = std::move(onDone);
    const auto sourceId = original->id;
    const auto safe = juce::Component::SafePointer<MainComponent>(this);

    auto job = std::make_unique<engine::RestoreJob>(
        engine::RestoreRequest{original->file, restoration},
        [safe, sourceId](engine::RestoreResult finished)
        {
            if (safe == nullptr)
                return;
            auto& self = *safe;
            self.restoreJob = 0;
            if (core::Job::isCancelledResult(finished.result))
            {
                self.finishRestore(false, "Restore cancelled.", false);
                return;
            }
            if (!finished.result.wasOk() || finished.file == juce::File())
            {
                self.finishRestore(false, "Couldn't restore: " + finished.result.getErrorMessage(), true);
                return;
            }

            // Decode the restored file, so its clips play as soon as they're swapped to it.
            self.restoreView.setStatus("Loading the restored audio" +
                                       juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6")));
            auto decodeJob = self.engine.createDecodeJob(finished.file);
            auto decoded = decodeJob->getResult();
            self.restoreDecodeJob = self.decodeQueue.add(
                std::move(decodeJob),
                [safe, sourceId, decoded, finished](const juce::Result& result)
                {
                    if (safe == nullptr)
                        return;
                    auto& me = *safe;
                    me.restoreDecodeJob = 0;
                    if (core::Job::isCancelledResult(result))
                    {
                        me.finishRestore(false, "Restore cancelled.", false);
                        return;
                    }
                    if (!result.wasOk() || decoded == nullptr || decoded->audio == nullptr)
                    {
                        me.finishRestore(false, "Couldn't load the restored audio: " + result.getErrorMessage(), true);
                        return;
                    }
                    me.engine.keepDecodedAudio(finished.file, *decoded);
                    const auto restoredId =
                        me.edit.useRestoredAudio(sourceId, finished.file, decoded->lengthSeconds, finished.settings);
                    if (restoredId.isNull())
                        me.finishRestore(false, "Couldn't restore: the track's audio has gone.", true);
                    else
                        me.finishRestore(true,
                                         finished.fromCache ? "Restored (from an earlier render). Undo or Switch "
                                                              "to Original to go back."
                                                            : "Restored. Undo or Switch to Original to go back.",
                                         false);
                });
        });

    restoreJob = jobQueue.add(std::move(job), {},
                              [safe, sourceId](double progress, const juce::String&)
                              {
                                  if (safe != nullptr && safe->restoreSource == sourceId)
                                      if (const auto& info = safe->restoreView.getTrack();
                                          info.has_value() && info->sourceId == sourceId)
                                          safe->restoreView.setProgress(static_cast<float>(progress));
                              });
    restoreView.setStatus({});
    updateRestoreView();
}

void MainComponent::finishRestore(bool swapped, const juce::String& message, bool isError)
{
    const auto shownHere = restoreView.getTrack().has_value() && restoreView.getTrack()->sourceId == restoreSource;
    restoreSource = juce::Uuid::null();
    auto done = std::move(restoreDone);
    restoreDone = {};
    restoreView.setBusy(false);
    if (shownHere || swapped)
        restoreView.setStatus(message, isError);
    if (isError)
        statusBar.setMessage(message);
    updateRestoreView();
    if (done)
        done(swapped);
}

void MainComponent::cancelRestore()
{
    if (restoreJob != 0)
        jobQueue.cancel(restoreJob);
    if (restoreDecodeJob != 0)
        decodeQueue.cancel(restoreDecodeJob);
}

void MainComponent::useRestoredVersion(const juce::Uuid& trackId, bool restored)
{
    const auto* track = edit.findTrack(trackId);
    if (const auto* original = track != nullptr ? originalSourceOf(edit, *track) : nullptr)
        edit.useSourceVersion(original->id, restored); // editChanged() updates the views
}

// --- the Restore section's batches -------------------------------------------------------------
void MainComponent::analyseAllForRestore()
{
    for (const auto& track : edit.getTracks())
        if (const auto* original = originalSourceOf(edit, track))
            if (restoreReports.count(original->file.getFullPathName()) == 0)
                analyseForRestore(original->file);
    updateRestoreOverview();
}

void MainComponent::restoreAll()
{
    if (restoreBatchRunning || restoreJob != 0 || restoreDecodeJob != 0)
        return;
    restoreBatch.clear();
    for (const auto& track : edit.getTracks())
        if (!track.clips.empty())
            restoreBatch.push_back(track.id);
    restoreBatchRunning = !restoreBatch.empty();
    restoreNextInBatch();
}

void MainComponent::restoreNextInBatch()
{
    while (restoreBatchRunning && !restoreBatch.empty())
    {
        const auto trackId = restoreBatch.front();
        restoreBatch.erase(restoreBatch.begin());
        const auto* track = edit.findTrack(trackId);
        const auto* original = track != nullptr ? originalSourceOf(edit, *track) : nullptr;
        // Tracks sharing audio are restored once; one already playing restored audio is left be.
        if (original == nullptr || edit.isUsingRestored(original->id))
            continue;

        const auto report = restoreReports.find(original->file.getFullPathName());
        const auto restoration = dsp::getSettingsForMode(dsp::RestoreMode::automatic,
                                                         report != restoreReports.end() ? &report->second : nullptr);
        const auto safe = juce::Component::SafePointer<MainComponent>(this);
        restoreTrack(trackId, restoration,
                     [safe](bool)
                     {
                         if (safe != nullptr)
                             juce::MessageManager::callAsync(
                                 [safe]
                                 {
                                     if (safe != nullptr)
                                         safe->restoreNextInBatch();
                                 });
                     });
        updateRestoreOverview();
        return;
    }
    restoreBatchRunning = false;
    restoreBatch.clear();
    updateRestoreOverview();
}

} // namespace gedit::app
