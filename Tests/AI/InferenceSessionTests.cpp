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

#include "AI/InferenceSession.h"

#include "Core/Jobs/Job.h"
#include "IO/ModelStore.h"

#include "../IO/Detail/TestHelpers.h"
#include "Detail/TestModels.h"

#include <thread>

namespace gedit::ai
{

class InferenceSessionTests : public juce::UnitTest
{
public:
    InferenceSessionTests() : juce::UnitTest("InferenceSession", "GEdit") {}

    // Values whose results (2x + 1) are exact in float16 too, so a Core ML run on the GPU or
    // Neural Engine gives the same numbers as the CPU.
    const std::vector<float> input{-1.5f, 0.0f, 0.25f, 3.0f};
    const std::vector<float> expected{-2.0f, 1.0f, 1.5f, 7.0f};

    std::unique_ptr<InferenceSession> createAffine(ExecutionProvider provider)
    {
        InferenceOptions options;
        options.preferredProvider = provider;
        std::unique_ptr<InferenceSession> session;
        const auto result = InferenceSession::create(makeAffineModel(), options, session);
        expect(result.wasOk(), result.getErrorMessage());
        expect((session != nullptr) == result.wasOk());
        return session;
    }

    InferenceSession::Inputs affineInputs() const { return {{"X", TensorView{{1, 4}, input}}}; }

    void runTest() override
    {
        beginTest("A model runs on the CPU with exact results");
        {
            auto session = createAffine(ExecutionProvider::cpu);
            if (session == nullptr)
                return;

            expect(session->getProvider() == ExecutionProvider::cpu);
            expect(!session->isPartlyOnCpu());
            expectEquals(session->getProviderDescription(), juce::String("CPU"));
            expect(session->getFallbackReason().isEmpty());
            expect(session->getInputNames() == std::vector<std::string>{"X"});
            expect(session->getOutputNames() == std::vector<std::string>{"Y"});

            InferenceSession::Outputs outputs;
            const auto result = session->run(affineInputs(), outputs);
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(static_cast<int>(outputs.size()), 1);
            expect(outputs["Y"].shape == std::vector<std::int64_t>{1, 4});
            expect(outputs["Y"].data == expected);
        }

        beginTest("An output buffer of the right size is written in place");
        {
            auto session = createAffine(ExecutionProvider::cpu);
            if (session == nullptr)
                return;

            InferenceSession::Outputs outputs;
            outputs["Y"] = Tensor{{1, 4}, std::vector<float>(4, 0.0f)};
            const auto* buffer = outputs["Y"].data.data();
            const auto result = session->run(affineInputs(), outputs);
            expect(result.wasOk(), result.getErrorMessage());
            expect(outputs["Y"].data.data() == buffer);
            expect(outputs["Y"].data == expected);
        }

        beginTest("CoreML requested: it runs on CoreML or falls back to the CPU, with the same results");
        {
            auto session = createAffine(ExecutionProvider::coreml);
            if (session == nullptr)
                return;

            logMessage("Provider: " + session->getProviderDescription() +
                       (session->getFallbackReason().isNotEmpty() ? " (" + session->getFallbackReason() + ")"
                                                                  : juce::String()));
#if !JUCE_MAC
            expect(session->getProvider() == ExecutionProvider::cpu);
            expect(session->getFallbackReason().isNotEmpty());
#endif
            if (session->getProvider() == ExecutionProvider::cpu)
                expect(session->getFallbackReason().isNotEmpty());

            InferenceSession::Outputs outputs;
            const auto result = session->run(affineInputs(), outputs);
            expect(result.wasOk(), result.getErrorMessage());
            expect(outputs["Y"].shape == std::vector<std::int64_t>{1, 4});
            expectEquals(static_cast<int>(outputs["Y"].data.size()), 4);
            for (size_t i = 0; i < expected.size() && i < outputs["Y"].data.size(); ++i)
                expectWithinAbsoluteError(outputs["Y"].data[i], expected[i], 1.0e-3f);
        }

        beginTest("A model read through io::ModelStore runs");
        {
            io::TestDirectory dir;
            io::ModelStore store(dir.get());
            expect(store.write("affine.onnx", makeAffineModel()).wasOk());

            juce::MemoryBlock bytes;
            expect(store.read("affine.onnx", bytes).wasOk());
            std::unique_ptr<InferenceSession> session;
            const auto created = InferenceSession::create(bytes, {}, session);
            expect(created.wasOk(), created.getErrorMessage());
            bytes.reset(); // the session doesn't need the bytes any more

            if (session != nullptr)
            {
                InferenceSession::Outputs outputs;
                expect(session->run(affineInputs(), outputs).wasOk());
                for (size_t i = 0; i < expected.size() && i < outputs["Y"].data.size(); ++i)
                    expectWithinAbsoluteError(outputs["Y"].data[i], expected[i], 1.0e-3f);
            }
        }

        beginTest("A bad model fails with a Result, never an exception");
        {
            for (auto provider : {ExecutionProvider::cpu, ExecutionProvider::coreml})
            {
                InferenceOptions options;
                options.preferredProvider = provider;
                std::unique_ptr<InferenceSession> session;

                const char garbage[] = "this is not an ONNX model";
                auto result = InferenceSession::create(juce::MemoryBlock(garbage, sizeof(garbage)), options, session);
                expect(result.failed());
                expect(session == nullptr);
                expect(result.getErrorMessage().isNotEmpty());

                result = InferenceSession::create(juce::MemoryBlock(), options, session);
                expect(result.failed());

                const auto model = makeAffineModel();
                result =
                    InferenceSession::create(juce::MemoryBlock(model.getData(), model.getSize() / 2), options, session);
                expect(result.failed());
                expect(session == nullptr);
            }
        }

        beginTest("Bad inputs and outputs fail with a Result");
        {
            auto session = createAffine(ExecutionProvider::cpu);
            if (session == nullptr)
                return;

            InferenceSession::Outputs outputs;
            expect(session->run({{"Nope", TensorView{{1, 4}, input}}}, outputs).failed());

            const std::vector<float> tooShort{1.0f, 2.0f};
            expect(session->run({{"X", TensorView{{1, 4}, tooShort}}}, outputs).failed());

            const std::vector<float> eight(8, 1.0f);
            expect(session->run({{"X", TensorView{{1, 8}, eight}}}, outputs).failed());

            InferenceSession::Outputs unknownOutput{{"Z", {}}};
            expect(session->run(affineInputs(), unknownOutput).failed());

            expect(session->run({}, outputs).failed());
        }

        beginTest("A run cancelled before it starts stops with the cancelled result");
        {
            auto session = createAffine(ExecutionProvider::cpu);
            if (session == nullptr)
                return;

            core::JobContext context;
            context.cancel();
            InferenceSession::Outputs outputs;
            const auto result = session->run(affineInputs(), outputs, &context.getCancelFlag());
            expect(core::Job::isCancelledResult(result), result.getErrorMessage());

            // An uncancelled flag doesn't get in the way.
            core::JobContext fresh;
            outputs.clear();
            expect(session->run(affineInputs(), outputs, &fresh.getCancelFlag()).wasOk());
            expect(outputs["Y"].data == expected);
        }

        beginTest("A run cancelled part-way through stops with the cancelled result");
        {
            // 4000 additions over 1M floats: many seconds of work if cancellation didn't work.
            constexpr int numNodes = 4000, length = 1 << 20;
            InferenceOptions options;
            options.preferredProvider = ExecutionProvider::cpu;
            std::unique_ptr<InferenceSession> session;
            const auto created = InferenceSession::create(makeSlowModel(numNodes, length), options, session);
            expect(created.wasOk(), created.getErrorMessage());
            if (session == nullptr)
                return;

            const std::vector<float> zeros(static_cast<size_t>(length), 0.0f);
            core::JobContext context;
            std::thread canceller(
                [&context]
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    context.cancel();
                });

            InferenceSession::Outputs outputs;
            const auto result =
                session->run({{"X", TensorView{{1, length}, zeros}}}, outputs, &context.getCancelFlag());
            canceller.join();
            expect(core::Job::isCancelledResult(result), result.getErrorMessage());
        }
    }
};

static InferenceSessionTests inferenceSessionTests;

} // namespace gedit::ai
