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

#include "AI/Stems.h"
#include "Core/Jobs/Job.h"
#include "Core/Jobs/JobQueue.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace gedit::io
{
class ModelStore;
}

namespace gedit::engine
{

/** True if every model in `models` is in `store` with its expected size (ai::ModelCatalogue::isInstalled;
    an empty list is installed). Any thread except the
    audio thread. */
bool areModelsInstalled(const std::vector<ai::ModelInfo>& models, const io::ModelStore& store);

/** Background job: downloads the models a feature needs (e.g. the stems of one ai::StemQuality) into
    an io::ModelStore, one after another, with io::Downloader (resumable, SHA-256 verified).

    Models already in the store (with the expected size) are skipped. Progress is weighted by each model's size, and the
    job's status line names the model being downloaded. Cancelling keeps the partial download, so
    installing again resumes it.

    Start it with start(), which runs it on a core::JobQueue and calls onProgress and onFinished on
    the message thread (like the app's other jobs, whose callbacks come through the queue). Or run()
    it directly with a core::JobContext in a test. */
class ModelInstallJob : public core::Job
{
public:
    /** Called on the message thread as models download: the model's index in the list, its own
        progress 0..1, the whole install's progress 0..1 and the model's display name. */
    using ProgressCallback =
        std::function<void(int modelIndex, float modelProgress, double overall, const juce::String& modelName)>;

    /** Installs `models` into the folder of `store`. Any thread. */
    ModelInstallJob(std::vector<ai::ModelInfo> models, const io::ModelStore& store);
    ~ModelInstallJob() override;

    /** Called on the message thread when the job has finished, failed or been cancelled
        (core::Job::isCancelledResult). Set before start(). */
    std::function<void(juce::Result)> onFinished;
    /** Called on the message thread as the job progresses. Set before start(). */
    ProgressCallback onProgress;

    /** Adds `job` to `queue` and wires its callbacks. Cancel with queue.cancel(id). Message thread. */
    static core::JobQueue::JobId start(core::JobQueue& queue, std::unique_ptr<ModelInstallJob> job);

    juce::Result run(core::JobContext& context) override;

    /** The models being installed. Any thread. */
    const std::vector<ai::ModelInfo>& getModels() const noexcept { return models; }

    /** Model `index`'s progress 0..1 (1 once installed or skipped). Any thread. */
    float getModelProgress(int index) const noexcept;

    /** The index of the model being downloaded (or last downloaded), -1 before the first. Any thread. */
    int getCurrentModel() const noexcept { return currentModel.load(); }

    /** The whole install's progress 0..1, weighted by model size. Any thread. */
    double getOverallProgress() const noexcept;

private:
    std::vector<ai::ModelInfo> models;
    juce::File folder;
    std::unique_ptr<std::atomic<float>[]> modelProgress;
    std::atomic<int> currentModel{-1};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModelInstallJob)
};

} // namespace gedit::engine
