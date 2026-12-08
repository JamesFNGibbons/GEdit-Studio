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

#include "AI/ChunkedRunner.h"

#include "AI/InferenceSession.h"
#include "Core/Jobs/Job.h"
#include "Core/MemoryGuard.h"
#include "DSP/Spectral/Istft.h"
#include "DSP/Spectral/Stft.h"

#include "Detail/TestModels.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <vector>

namespace gedit::ai
{

class ChunkedRunnerTests : public juce::UnitTest
{
public:
    ChunkedRunnerTests() : juce::UnitTest("ChunkedRunner", "GEdit") {}

    static juce::AudioBuffer<float> makeNoise(int length, juce::int64 seed)
    {
        juce::Random random(seed);
        juce::AudioBuffer<float> buffer(2, length);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < length; ++i)
                buffer.setSample(ch, i, random.nextFloat() * 2.0f - 1.0f);
        return buffer;
    }

    /** Largest |a - b| over samples [from, to) of every channel. */
    static float maxError(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from, int to)
    {
        float worst = 0.0f;
        from = juce::jmax(0, from);
        to = juce::jmin(to, a.getNumSamples());
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = from; i < to; ++i)
                worst = juce::jmax(worst, std::abs(a.getSample(ch, i) - b.getSample(ch, i)));
        return worst;
    }

    static float toDb(float error) { return juce::Decibels::gainToDecibels(error, -300.0f); }

    /** Two stems that sum to the input: 0.25 x and 0.75 x. */
    static juce::Result splitModel(const juce::AudioBuffer<float>& chunk, std::vector<juce::AudioBuffer<float>>& stems)
    {
        for (int ch = 0; ch < chunk.getNumChannels(); ++ch)
            for (int i = 0; i < chunk.getNumSamples(); ++i)
            {
                stems[0].setSample(ch, i, 0.25f * chunk.getSample(ch, i));
                stems[1].setSample(ch, i, 0.75f * chunk.getSample(ch, i));
            }
        return juce::Result::ok();
    }

    /** Output positions where some chunk starts or ends, or a fade starts or ends. */
    static std::set<int> boundaries(const ChunkedRunner& runner, const ChunkSettings& settings, int length)
    {
        std::set<int> result;
        const auto pad = runner.getPadding(length);
        const auto fade = settings.fadeLength > 0 ? settings.fadeLength : settings.chunkLength / 10;
        for (int i = 0; i < runner.getNumChunks(length); ++i)
        {
            const auto start = i * runner.getStep() - pad;
            for (const auto offset : {0, fade, settings.chunkLength - fade, settings.chunkLength})
                if (start + offset >= 0 && start + offset < length)
                    result.insert(start + offset);
        }
        return result;
    }

    void runTest() override
    {
        beginTest("Identity: two stems that sum to the input reconstruct it, with no seams");
        {
            const auto input = makeNoise(100000, 1); // many chunks, not a multiple of anything
            float worstOverall = 0.0f, worstSeam = 0.0f;
            for (const auto window : {ChunkWindow::fade, ChunkWindow::hann})
                for (const auto overlap : {1, 2, 4})
                {
                    ChunkSettings settings;
                    settings.chunkLength = 8820;
                    settings.numOverlap = overlap;
                    settings.numStems = 2;
                    settings.window = window;
                    ChunkedRunner runner(settings);

                    core::JobContext context;
                    std::vector<juce::AudioBuffer<float>> stems;
                    const auto result = runner.run(input, splitModel, stems, context);
                    expect(result.wasOk(), result.getErrorMessage());
                    expectEquals(static_cast<int>(stems.size()), 2);
                    expectEquals(stems[0].getNumSamples(), input.getNumSamples());

                    juce::AudioBuffer<float> sum(stems[0]);
                    sum.addFrom(0, 0, stems[1], 0, 0, sum.getNumSamples());
                    sum.addFrom(1, 0, stems[1], 1, 0, sum.getNumSamples());

                    const auto overall = maxError(sum, input, 0, input.getNumSamples());
                    expectLessThan(toDb(overall), -90.0f);
                    worstOverall = juce::jmax(worstOverall, overall);

                    // Look closely at every place a chunk or fade starts or ends.
                    const auto edges = boundaries(runner, settings, input.getNumSamples());
                    expect(edges.size() > 10);
                    for (const auto edge : edges)
                    {
                        const auto seam = maxError(sum, input, edge - 64, edge + 64);
                        expectLessThan(toDb(seam), -90.0f, "seam at " + juce::String(edge));
                        worstSeam = juce::jmax(worstSeam, seam);
                    }

                    // Each stem keeps its own share.
                    juce::AudioBuffer<float> quarter(input);
                    quarter.applyGain(0.25f);
                    expectLessThan(toDb(maxError(stems[0], quarter, 0, input.getNumSamples())), -90.0f);
                }
            logMessage("Identity: worst error " + juce::String(toDb(worstOverall), 1) + " dB, worst around a seam " +
                       juce::String(toDb(worstSeam), 1) + " dB (full scale = 1)");
        }

        beginTest("Unblend's chunking: a quarter overlap (stepLength) and the triangular split weight");
        {
            ChunkSettings settings;
            settings.chunkLength = 8820;
            settings.numOverlap = 1;
            settings.stepLength = static_cast<int>(8820 * 0.75);
            settings.numStems = 2;
            settings.window = ChunkWindow::triangular;
            ChunkedRunner runner(settings);
            expectEquals(runner.getStep(), 6615);

            // _split_weight: 1 .. L/2 rising, then falling to 1, over its peak; never zero.
            const auto& window = runner.getWindow();
            expectWithinAbsoluteError(window.front(), 1.0f / 4410.0f, 1.0e-9f);
            expectWithinAbsoluteError(window[4409], 1.0f, 1.0e-9f);
            expectWithinAbsoluteError(window[4410], 1.0f, 1.0e-9f);
            expectWithinAbsoluteError(window.back(), 1.0f / 4410.0f, 1.0e-9f);

            const auto input = makeNoise(100000, 6);
            core::JobContext context;
            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = runner.run(input, splitModel, stems, context);
            expect(result.wasOk(), result.getErrorMessage());
            if (stems.size() == 2)
            {
                juce::AudioBuffer<float> sum(stems[0]);
                sum.addFrom(0, 0, stems[1], 0, 0, sum.getNumSamples());
                sum.addFrom(1, 0, stems[1], 1, 0, sum.getNumSamples());
                expectLessThan(toDb(maxError(sum, input, 0, input.getNumSamples())), -90.0f);
            }
        }

        beginTest("A per-sample model run in chunks equals one pass over the whole input");
        {
            const auto input = makeNoise(54321, 2);
            const auto model = [](const juce::AudioBuffer<float>& in, std::vector<juce::AudioBuffer<float>>& out)
            {
                for (int ch = 0; ch < in.getNumChannels(); ++ch)
                    for (int i = 0; i < in.getNumSamples(); ++i)
                    {
                        const auto x = in.getSample(ch, i);
                        out[0].setSample(ch, i, 0.5f * x + 0.1f);
                        out[1].setSample(ch, i, x * x);
                        out[2].setSample(ch, i, -1.5f * x);
                    }
                return juce::Result::ok();
            };

            std::vector<juce::AudioBuffer<float>> single(3, juce::AudioBuffer<float>(2, input.getNumSamples()));
            expect(model(input, single).wasOk());

            ChunkSettings settings;
            settings.chunkLength = 4096;
            settings.numOverlap = 4;
            settings.numStems = 3;
            ChunkedRunner runner(settings);
            core::JobContext context;
            std::vector<juce::AudioBuffer<float>> chunked;
            expect(runner.run(input, model, chunked, context).wasOk());

            float worst = 0.0f;
            for (int s = 0; s < 3; ++s)
                worst = juce::jmax(worst, maxError(chunked[static_cast<size_t>(s)], single[static_cast<size_t>(s)], 0,
                                                   input.getNumSamples()));
            expectLessThan(toDb(worst), -100.0f);
            logMessage("Per-sample model, chunked vs single pass: " + juce::String(toDb(worst), 1) + " dB");
        }

        beginTest("An STFT-domain model (STFT -> identity -> iSTFT per chunk) joins seamlessly");
        {
            const auto input = makeNoise(60000, 3);
            dsp::Stft stft(2048, 441);
            dsp::Istft istft(2048, 441);
            dsp::Spectrogram spectrum;
            const auto model = [&](const juce::AudioBuffer<float>& in, std::vector<juce::AudioBuffer<float>>& out)
            {
                stft.process(in, spectrum);
                istft.process(spectrum.data, spectrum.numChannels, spectrum.numFrames, in.getNumSamples(),
                              out[0].getArrayOfWritePointers());
                return juce::Result::ok();
            };

            ChunkSettings settings;
            settings.chunkLength = 441 * 30;
            settings.numOverlap = 2;
            ChunkedRunner runner(settings);
            core::JobContext context;
            std::vector<juce::AudioBuffer<float>> stems;
            expect(runner.run(input, model, stems, context).wasOk());
            const auto error = maxError(stems[0], input, 0, input.getNumSamples());
            expectLessThan(toDb(error), -90.0f);
            logMessage("STFT-domain identity, chunked: " + juce::String(toDb(error), 1) + " dB");
        }

        beginTest("Progress rises monotonically to 1, and buffers are reused between chunks");
        {
            std::vector<double> progress;
            core::JobContext context;
            std::set<const float*> chunkPointers, stemPointers;

            ChunkSettings settings;
            settings.chunkLength = 1000;
            settings.numOverlap = 2;
            ChunkedRunner runner(settings);
            const auto model = [&](const juce::AudioBuffer<float>& in, std::vector<juce::AudioBuffer<float>>& out)
            {
                progress.push_back(context.getProgress());
                chunkPointers.insert(in.getReadPointer(0));
                stemPointers.insert(out[0].getReadPointer(0));
                out[0].makeCopyOf(in, true);
                return juce::Result::ok();
            };

            std::vector<juce::AudioBuffer<float>> stems;
            expect(runner.run(makeNoise(20000, 4), model, stems, context).wasOk());
            expectEquals(static_cast<int>(progress.size()), runner.getNumChunks(20000));
            for (size_t i = 1; i < progress.size(); ++i)
                expect(progress[i] > progress[i - 1]);
            expectEquals(context.getProgress(), 1.0);
            expectEquals(static_cast<int>(chunkPointers.size()), 1);
            expectEquals(static_cast<int>(stemPointers.size()), 1);
        }

        beginTest("Cancelling stops part-way with the cancelled result");
        {
            core::JobContext context;
            int calls = 0;
            ChunkSettings settings;
            settings.chunkLength = 1000;
            ChunkedRunner runner(settings);
            const auto model = [&](const juce::AudioBuffer<float>& in, std::vector<juce::AudioBuffer<float>>& out)
            {
                if (++calls == 3)
                    context.cancel();
                out[0].makeCopyOf(in, true);
                return juce::Result::ok();
            };

            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = runner.run(makeNoise(50000, 5), model, stems, context);
            expect(core::Job::isCancelledResult(result), result.getErrorMessage());
            expectEquals(calls, 3);
            expectLessThan(context.getProgress(), 0.5);
            expectGreaterThan(context.getProgress(), 0.0);
        }

        beginTest("A failing model stops the run with its message");
        {
            ChunkSettings settings;
            settings.chunkLength = 1000;
            ChunkedRunner runner(settings);
            core::JobContext context;
            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = runner.run(
                makeNoise(5000, 6), [](const auto&, auto&) { return juce::Result::fail("Model broke."); }, stems,
                context);
            expect(result.failed());
            expectEquals(result.getErrorMessage(), juce::String("Model broke."));

            ChunkedRunner invalid(ChunkSettings{});
            expect(invalid.run(makeNoise(10, 7), splitModel, stems, context).failed());
        }

        beginTest("Running short of memory stops the run cleanly, before the next chunk, with the guard's message");
        {
            constexpr std::int64_t gigabyte = std::int64_t{1024} * 1024 * 1024;
            int probes = 0;
            const core::MemoryGuard::ScopedOverride lowAfterTwo(
                [&probes]
                {
                    ++probes;
                    return std::optional<std::int64_t>(probes <= 2 ? 8 * gigabyte : gigabyte / 2);
                });

            ChunkSettings settings;
            settings.chunkLength = 1000;
            ChunkedRunner runner(settings);
            core::JobContext context;
            int calls = 0;
            const auto model = [&calls](const juce::AudioBuffer<float>& in, std::vector<juce::AudioBuffer<float>>& out)
            {
                ++calls;
                out[0].makeCopyOf(in, true);
                return juce::Result::ok();
            };

            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = runner.run(makeNoise(50000, 8), model, stems, context);
            expect(result.failed());
            expect(!core::Job::isCancelledResult(result));
            expectEquals(result.getErrorMessage(), core::MemoryGuard::getLowMemoryMessage());
            expectEquals(calls, 2);
            expectEquals(probes, 3);
        }

        beginTest("Input shorter than one chunk (and empty input) works");
        {
            ChunkSettings settings;
            settings.chunkLength = 4096;
            settings.numOverlap = 4;
            settings.numStems = 2;
            ChunkedRunner runner(settings);
            for (const auto length : {1, 2, 300, 2047, 2049, 4095, 4096, 5000})
            {
                const auto input = makeNoise(length, 8);
                core::JobContext context;
                std::vector<juce::AudioBuffer<float>> stems;
                expect(runner.run(input, splitModel, stems, context).wasOk());
                expectEquals(stems[0].getNumSamples(), length);
                juce::AudioBuffer<float> sum(stems[0]);
                sum.addFrom(0, 0, stems[1], 0, 0, length);
                sum.addFrom(1, 0, stems[1], 1, 0, length);
                expectLessThan(toDb(maxError(sum, input, 0, length)), -90.0f, "length " + juce::String(length));
            }

            core::JobContext context;
            std::vector<juce::AudioBuffer<float>> stems;
            expect(runner.run(juce::AudioBuffer<float>(2, 0), splitModel, stems, context).wasOk());
            expectEquals(stems[1].getNumSamples(), 0);
        }

        beginTest("End to end: chunks run through an ONNX model in an InferenceSession");
        {
            constexpr int chunkLength = 2048;
            InferenceOptions options;
            options.preferredProvider = ExecutionProvider::cpu;
            std::unique_ptr<InferenceSession> session;
            // Y = 2X + 1 over a [1, 2 * chunkLength] tensor: the stereo chunk, channel after channel.
            const auto created = InferenceSession::create(makeAffineModel(2 * chunkLength), options, session);
            expect(created.wasOk(), created.getErrorMessage());
            if (session == nullptr)
                return;

            core::JobContext context;
            std::vector<float> flat(2 * chunkLength);
            InferenceSession::Outputs outputs;
            const auto model = [&](const juce::AudioBuffer<float>& in, std::vector<juce::AudioBuffer<float>>& out)
            {
                for (int ch = 0; ch < 2; ++ch)
                    std::copy(in.getReadPointer(ch), in.getReadPointer(ch) + chunkLength,
                              flat.begin() + ch * chunkLength);
                const auto result =
                    session->run({{"X", TensorView{{1, 2 * chunkLength}, flat}}}, outputs, &context.getCancelFlag());
                if (result.failed())
                    return result;
                const auto& y = outputs["Y"].data;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < chunkLength; ++i)
                    {
                        const auto value = y[static_cast<size_t>(ch * chunkLength + i)];
                        out[0].setSample(ch, i, value);                 // the model's output
                        out[1].setSample(ch, i, (value - 1.0f) * 0.5f); // undone: the input again
                    }
                return juce::Result::ok();
            };

            ChunkSettings settings;
            settings.chunkLength = chunkLength;
            settings.numOverlap = 2;
            settings.numStems = 2;
            ChunkedRunner runner(settings);
            const auto input = makeNoise(20000, 9);
            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = runner.run(input, model, stems, context);
            expect(result.wasOk(), result.getErrorMessage());

            juce::AudioBuffer<float> expected(input);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < input.getNumSamples(); ++i)
                    expected.setSample(ch, i, 2.0f * input.getSample(ch, i) + 1.0f);
            expectLessThan(toDb(maxError(stems[0], expected, 0, input.getNumSamples())), -90.0f);
            expectLessThan(toDb(maxError(stems[1], input, 0, input.getNumSamples())), -90.0f);
            expectEquals(context.getProgress(), 1.0);
        }

        testOutOfOrder();
    }

    /** A model whose output depends on the whole chunk, non-linearly, so any mistake in how chunks
        are joined shows: stem 0 = tanh(1.7 x) + the chunk's mean, stem 1 = x * x - the chunk's first
        sample. */
    static juce::Result nonLinearModel(const juce::AudioBuffer<float>& chunk,
                                       std::vector<juce::AudioBuffer<float>>& stems)
    {
        for (int ch = 0; ch < chunk.getNumChannels(); ++ch)
        {
            double sum = 0.0;
            for (int i = 0; i < chunk.getNumSamples(); ++i)
                sum += static_cast<double>(chunk.getSample(ch, i));
            const auto mean = static_cast<float>(sum / static_cast<double>(chunk.getNumSamples()));
            const auto first = chunk.getSample(ch, 0);
            for (int i = 0; i < chunk.getNumSamples(); ++i)
            {
                const auto x = chunk.getSample(ch, i);
                stems[0].setSample(ch, i, std::tanh(1.7f * x) + mean);
                stems[1].setSample(ch, i, x * x - first);
            }
        }
        return juce::Result::ok();
    }

    void testOutOfOrder()
    {
        beginTest("Out of order: starting at any chunk and wrapping round gives exactly the in-order output");
        {
            struct Case
            {
                int chunkLength, numOverlap, length;
                ChunkWindow window;
                int stepLength; // 0: chunkLength / numOverlap
            };
            const Case cases[] = {
                {1000, 2, 9876, ChunkWindow::fade, 0},  // MSST's num_overlap 2
                {1000, 4, 7777, ChunkWindow::hann, 0},  // more chunks reach each stretch
                {999, 4, 5003, ChunkWindow::fade, 0},   // the step doesn't divide the chunk
                {1000, 2, 1500, ChunkWindow::fade, 0},  // too short to pad
                {1000, 1, 4321, ChunkWindow::fade, 0},  // butt-joined
                {1024, 3, 20000, ChunkWindow::hann, 0}, // many chunks
                // Unblend's split_overlap 0.25 (the RoFormers' and HT Demucs' / SCNet's): a step of
                // int(0.75 x chunk), which doesn't divide the chunk, with the triangular weight.
                {1000, 1, 9876, ChunkWindow::triangular, 750},
                {5888, 1, 30011, ChunkWindow::triangular, 4416}, // BS-RoFormer SW's 588800 / 441600, scaled
                {999, 1, 6007, ChunkWindow::triangular, 749},    // odd chunk, odd step
                {1000, 1, 480, ChunkWindow::triangular, 750},    // too short to pad
                {1000, 1, 8000, ChunkWindow::triangular, 400},   // three chunks reach each stretch
            };

            for (const auto& c : cases)
            {
                ChunkSettings settings;
                settings.chunkLength = c.chunkLength;
                settings.numOverlap = c.numOverlap;
                settings.stepLength = c.stepLength;
                settings.numStems = 2;
                settings.window = c.window;
                const auto input = makeNoise(c.length, c.length);

                ChunkedRunner inOrder(settings);
                std::vector<juce::AudioBuffer<float>> expected;
                core::JobContext context;
                expect(inOrder.run(input, nonLinearModel, expected, context).wasOk());

                ChunkedRunner rotated(settings);
                const auto numChunks = rotated.getNumChunks(c.length);
                for (int firstChunk = 0; firstChunk < numChunks; ++firstChunk)
                {
                    std::vector<juce::AudioBuffer<float>> got(2, juce::AudioBuffer<float>(2, c.length));
                    std::vector<int> timesWritten(static_cast<size_t>(c.length), 0);
                    std::vector<int> firstWrites;

                    const ChunkedRunner::ReadInputAt read =
                        [&input, &c](juce::AudioBuffer<float>& dest, int destStart, int position, int count)
                    {
                        for (int ch = 0; ch < 2; ++ch)
                            for (int i = 0; i < count; ++i)
                                dest.setSample(ch, destStart + i,
                                               position + i < c.length ? input.getSample(ch, position + i) : 0.0f);
                        return juce::Result::ok();
                    };
                    const ChunkedRunner::WriteStemsAt write =
                        [&got, &timesWritten, &firstWrites](const std::vector<juce::AudioBuffer<float>>& stems,
                                                            int startSample, int position, int count)
                    {
                        firstWrites.push_back(position);
                        for (size_t s = 0; s < 2; ++s)
                            for (int ch = 0; ch < 2; ++ch)
                                got[s].copyFrom(ch, position, stems[s], ch, startSample, count);
                        for (int i = 0; i < count; ++i)
                            ++timesWritten[static_cast<size_t>(position + i)];
                        return juce::Result::ok();
                    };

                    core::JobContext rotatedContext;
                    const auto result =
                        rotated.runFrom(2, c.length, firstChunk, read, nonLinearModel, write, rotatedContext);
                    expect(result.wasOk(), result.getErrorMessage());
                    expectEquals(rotatedContext.getProgress(), 1.0);

                    // Every sample written once ...
                    int notOnce = 0;
                    for (const auto times : timesWritten)
                        if (times != 1)
                            ++notOnce;
                    expectEquals(notOnce, 0);

                    // ... bit-identical to the in-order run ...
                    int different = 0;
                    for (size_t s = 0; s < 2; ++s)
                        for (int ch = 0; ch < 2; ++ch)
                            for (int i = 0; i < c.length; ++i)
                                if (!juce::exactlyEqual(got[s].getSample(ch, i), expected[s].getSample(ch, i)))
                                    ++different;
                    expectEquals(different, 0);

                    // ... starting where the chunk asked for finishes its stretch, not before. Near the
                    // end, the chunks left before the wrap may cover only the end padding: then the
                    // first write comes after the wrap.
                    const auto step = rotated.getStep();
                    const auto pad = rotated.getPadding(c.length);
                    const auto reach = (c.chunkLength + step - 1) / step;
                    const auto heldCount = firstChunk > 0 ? juce::jmin(reach - 1, numChunks - firstChunk) : 0;
                    const auto writesBeforeWrap = (firstChunk + heldCount) * step < pad + c.length;
                    if (!firstWrites.empty() && writesBeforeWrap)
                        expectGreaterOrEqual(firstWrites.front(), juce::jmax(0, firstChunk * step - pad));
                }

                // getChunkAt: the chunk whose stretch (padded positions [i * step, (i + 1) * step))
                // finishes a sample; the last chunk finishes whatever is left.
                for (const auto sample : {0, c.length / 2, c.length - 1})
                {
                    const auto at = rotated.getChunkAt(sample, c.length);
                    const auto padded = sample + rotated.getPadding(c.length);
                    expect(at * rotated.getStep() <= padded);
                    expect(padded < (at + 1) * rotated.getStep() || at == numChunks - 1);
                }
            }
        }
    }
};

static ChunkedRunnerTests chunkedRunnerTests;

} // namespace gedit::ai
