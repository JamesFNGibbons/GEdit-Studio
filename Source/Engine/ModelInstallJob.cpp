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

#include "Engine/ModelInstallJob.h"

#include "AI/Separation/ModelCatalogue.h"
#include "IO/Downloader.h"
#include "IO/ModelStore.h"

namespace gedit::engine
{

bool areModelsInstalled(const std::vector<ai::ModelInfo>& models, const io::ModelStore& store)
{
    for (const auto& model : models)
        if (!ai::ModelCatalogue::isInstalled(model, store))
            return false;
    return true;
}

ModelInstallJob::ModelInstallJob(std::vector<ai::ModelInfo> modelsToInstall, const io::ModelStore& store)
    : Job(modelsToInstall.size() == 1 ? "Downloading " + modelsToInstall.front().displayName : "Downloading models"),
      models(std::move(modelsToInstall)),
      folder(store.getFolder()),
      modelProgress(std::make_unique<std::atomic<float>[]>(models.size()))
{
    for (size_t i = 0; i < models.size(); ++i)
        modelProgress[i].store(0.0f);
}

ModelInstallJob::~ModelInstallJob() = default;

float ModelInstallJob::getModelProgress(int index) const noexcept
{
    return index >= 0 && static_cast<size_t>(index) < models.size() ? modelProgress[static_cast<size_t>(index)].load()
                                                                    : 0.0f;
}

double ModelInstallJob::getOverallProgress() const noexcept
{
    // Weighted by size, so a 600 MB model moves the bar more than a 30 MB one. Models of unknown
    // size count as the average of the known ones (or all equal if none are known).
    double known = 0.0;
    int numKnown = 0;
    for (const auto& model : models)
        if (model.sizeBytes > 0)
        {
            known += static_cast<double>(model.sizeBytes);
            ++numKnown;
        }
    const auto fallback = numKnown > 0 ? known / numKnown : 1.0;

    double total = 0.0, done = 0.0;
    for (size_t i = 0; i < models.size(); ++i)
    {
        const auto weight = models[i].sizeBytes > 0 ? static_cast<double>(models[i].sizeBytes) : fallback;
        total += weight;
        done += weight * static_cast<double>(modelProgress[i].load());
    }
    return total > 0.0 ? done / total : 1.0;
}

core::JobQueue::JobId ModelInstallJob::start(core::JobQueue& queue, std::unique_ptr<ModelInstallJob> job)
{
    jassert(job != nullptr);
    auto* raw = job.get(); // alive until its completion callback has run, so during every progress callback
    auto finished = std::move(job->onFinished);
    auto progress = std::move(job->onProgress);

    return queue.add(
        std::move(job),
        [finished](const juce::Result& result)
        {
            if (finished)
                finished(result);
        },
        [raw, progress](double, const juce::String&)
        {
            if (!progress)
                return;
            const auto index = raw->getCurrentModel();
            if (index < 0)
                return; // the queue's opening report arrives before the job has started its first model
            const auto& name = raw->getModels()[static_cast<size_t>(index)].displayName;
            progress(index, raw->getModelProgress(index), raw->getOverallProgress(), name);
        });
}

juce::Result ModelInstallJob::run(core::JobContext& context)
{
    const io::ModelStore store(folder);
    const auto count = static_cast<int>(models.size());

    for (int i = 0; i < count; ++i)
    {
        if (context.isCancelled())
            return cancelledResult();

        const auto& model = models[static_cast<size_t>(i)];
        auto& progress = modelProgress[static_cast<size_t>(i)];
        currentModel.store(i);

        if (ai::ModelCatalogue::isInstalled(model, store))
        {
            progress.store(1.0f);
            context.setProgress(getOverallProgress());
            continue;
        }
        if (!io::ModelStore::isValidFileName(model.fileName))
            return juce::Result::fail("\"" + model.fileName + "\" isn't a valid model file name.");
        if (model.url.isEmpty())
            return juce::Result::fail(model.displayName + " can't be downloaded. Copy " + model.fileName + " into " +
                                      folder.getFullPathName() + " instead.");

        context.setStatus(count > 1
                              ? model.displayName + " (" + juce::String(i + 1) + " of " + juce::String(count) + ")"
                              : model.displayName);

        io::Downloader::Options options;
        options.expectedSha256 = model.sha256;
        options.expectedSize = model.sizeBytes;
        options.cancelFlag = &context.getCancelFlag();
        options.onProgress = [this, &progress, &context](juce::int64 done, juce::int64 total)
        {
            progress.store(total > 0 ? static_cast<float>(static_cast<double>(done) / static_cast<double>(total))
                                     : 0.0f);
            context.setProgress(getOverallProgress());
        };

        const auto result = io::Downloader::download(juce::URL(model.url), store.getFile(model.fileName), options);
        if (result.failed())
            return context.isCancelled() ? cancelledResult() : result;

        progress.store(1.0f);
        context.setProgress(getOverallProgress());
    }

    context.setProgress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::engine
