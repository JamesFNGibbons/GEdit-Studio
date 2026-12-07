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

#include "IO/ModelStore.h"
#include "IO/Sha256Hasher.h"

#include "../IO/Detail/TestHelpers.h"

namespace gedit::engine
{

class ModelInstallJobTests : public juce::UnitTest
{
public:
    ModelInstallJobTests() : juce::UnitTest("ModelInstallJob", "GEdit") {}

    static juce::MemoryBlock makeBytes(size_t size, int seed)
    {
        juce::MemoryBlock block(size);
        for (size_t i = 0; i < size; ++i)
            block[i] = static_cast<char>((i * 7 + static_cast<size_t>(seed) * 13) & 0xff);
        return block;
    }

    static juce::String hashOf(const juce::MemoryBlock& block)
    {
        return io::Sha256Hasher::hash(block.getData(), block.getSize());
    }

    /** A model served from a file in `dir` through a file:// URL. */
    static ai::ModelInfo makeModel(const io::TestDirectory& dir, const juce::String& id, size_t size, int seed)
    {
        const auto bytes = makeBytes(size, seed);
        const auto source = dir.getChild("Server").getChildFile(id + ".bin");
        [[maybe_unused]] const auto created = source.getParentDirectory().createDirectory();
        [[maybe_unused]] const auto written = source.replaceWithData(bytes.getData(), bytes.getSize());

        ai::ModelInfo model;
        model.id = id;
        model.displayName = "Model " + id;
        model.fileName = id + ".onnx";
        model.url = juce::URL(source).toString(false);
        model.sha256 = hashOf(bytes);
        model.sizeBytes = static_cast<juce::int64>(size);
        return model;
    }

    void runTest() override
    {
        beginTest("Installs every missing model, skipping ones already there");
        {
            io::TestDirectory dir;
            const io::ModelStore store(dir.getChild("Models"));
            const std::vector<ai::ModelInfo> models{makeModel(dir, "a", 30'000, 1), makeModel(dir, "b", 90'000, 2),
                                                    makeModel(dir, "c", 10, 3)};
            // "b" is installed already (the right size, so it counts) and is left alone; "c" is there
            // but the wrong size, so it is downloaded again.
            const auto installedB = makeBytes(90'000, 9);
            expect(store.write("b.onnx", installedB).wasOk());
            expect(store.write("c.onnx", makeBytes(3, 9)).wasOk());
            expect(!areModelsInstalled(models, store));
            expect(areModelsInstalled({}, store));

            ModelInstallJob job(models, store);
            expectEquals(job.getOverallProgress(), 0.0);
            core::JobContext context;
            const auto result = job.run(context);
            expect(result.wasOk(), result.getErrorMessage());
            expect(areModelsInstalled(models, store));
            juce::MemoryBlock b;
            expect(store.read("b.onnx", b).wasOk());
            expect(b == installedB);
            expectEquals(store.getFile("c.onnx").getSize(), juce::int64{10});
            expectEquals(store.getFile("a.onnx").getSize(), juce::int64{30'000});
            for (int i = 0; i < 3; ++i)
                expectEquals(job.getModelProgress(i), 1.0f);
            expectEquals(job.getOverallProgress(), 1.0);
            expectEquals(context.getProgress(), 1.0);
            expectEquals(job.getCurrentModel(), 2);
        }

        beginTest("Progress is weighted by size");
        {
            io::TestDirectory dir;
            const io::ModelStore store(dir.getChild("Models"));
            auto small = makeModel(dir, "small", 100, 1);
            auto big = makeModel(dir, "big", 300, 2);
            expect(store.write("small.onnx", makeBytes(100, 1)).wasOk());
            // Run only the second model's skip: install with the big model's source missing, so it
            // fails after the small one counts as done.
            big.url = juce::URL(dir.getChild("missing.bin")).toString(false);
            ModelInstallJob job({small, big}, store);
            core::JobContext context;
            expect(job.run(context).failed());
            expectWithinAbsoluteError(job.getOverallProgress(), 0.25, 1.0e-9);
        }

        beginTest("A corrupted download fails the install and leaves nothing behind");
        {
            io::TestDirectory dir;
            const io::ModelStore store(dir.getChild("Models"));
            auto model = makeModel(dir, "bad", 5'000, 4);
            model.sha256 = hashOf(makeBytes(10, 0));
            ModelInstallJob job({model}, store);
            core::JobContext context;
            const auto result = job.run(context);
            expect(result.failed());
            expect(!store.contains("bad.onnx"));
            expect(!store.hasPartialDownload("bad.onnx"));
        }

        beginTest("A model with no URL can't be installed");
        {
            io::TestDirectory dir;
            const io::ModelStore store(dir.getChild("Models"));
            auto model = makeModel(dir, "manual", 10, 5);
            model.url = {};
            ModelInstallJob job({model}, store);
            core::JobContext context;
            expect(job.run(context).failed());
        }

        beginTest("A cancelled install returns the cancelled result");
        {
            io::TestDirectory dir;
            const io::ModelStore store(dir.getChild("Models"));
            ModelInstallJob job({makeModel(dir, "a", 10, 1)}, store);
            core::JobContext context;
            context.cancel();
            expect(core::Job::isCancelledResult(job.run(context)));
            expect(!store.contains("a.onnx"));
        }

        beginTest("start() runs on a queue and reports progress and the result on the message thread");
        {
            io::TestDirectory dir;
            const io::ModelStore store(dir.getChild("Models"));
            const std::vector<ai::ModelInfo> models{makeModel(dir, "a", 200'000, 1), makeModel(dir, "b", 100'000, 2)};

            core::JobQueue queue(1);
            auto job = std::make_unique<ModelInstallJob>(models, store);
            bool finished = false;
            juce::Result outcome = juce::Result::fail("not run");
            double lastOverall = 0.0;
            juce::StringArray names;
            job->onFinished = [&](juce::Result result)
            {
                expect(juce::MessageManager::getInstance()->isThisTheMessageThread());
                finished = true;
                outcome = result;
            };
            job->onProgress = [&](int index, float modelProgress, double overall, const juce::String& name)
            {
                expect(index >= 0 && index < 2);
                expect(modelProgress >= 0.0f && modelProgress <= 1.0f);
                expect(overall + 1.0e-9 >= lastOverall);
                lastOverall = overall;
                names.addIfNotAlreadyThere(name);
            };
            ModelInstallJob::start(queue, std::move(job));

            const auto deadline = juce::Time::getMillisecondCounter() + 10'000u;
            while (!finished && juce::Time::getMillisecondCounter() < deadline)
            {
                queue.dispatchPendingCallbacks();
                juce::Thread::sleep(1);
            }
            expect(finished);
            expect(outcome.wasOk(), outcome.getErrorMessage());
            expect(areModelsInstalled(models, store));
            // A fast local install can finish before any progress callback is delivered; any that did arrive name a model.
            for (const auto& name : names)
                expect(name == "Model a" || name == "Model b", name);
        }
    }
};

static ModelInstallJobTests modelInstallJobTests;

} // namespace gedit::engine
