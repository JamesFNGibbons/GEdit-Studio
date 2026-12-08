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

#include "AI/Separation/ModelCatalogue.h"
#include "AI/Separation/RoFormerSeparator.h"

#include "Core/Jobs/Job.h"
#include "IO/ModelStore.h"

#include "Detail/TestModels.h"

#include <cmath>
#include <initializer_list>
#include <vector>

namespace gedit::ai
{

class RoFormerSeparatorTests : public juce::UnitTest
{
public:
    RoFormerSeparatorTests() : juce::UnitTest("RoFormerSeparator", "GEdit") {}

    // A tiny geometry (the real ones are 2048 / 512 or 441): n_fft 8, hop 2, 64-sample segments, so
    // F = 5 and T = 33.
    static RoFormerParameters smallParameters(int numStems, bool complement)
    {
        RoFormerParameters p;
        p.modelId = "test";
        p.fftSize = 8;
        p.winLength = 8;
        p.hopSize = 2;
        p.segmentSamples = 64;
        p.numStems = numStems;
        p.outputComplement = complement;
        p.sources = complement ? std::vector<juce::String>{"vocals", "other"}
                               : std::vector<juce::String>{"bass", "drums", "other", "vocals", "guitar", "piano"};
        return p;
    }

    static ModelMetadata smallMetadata()
    {
        return {{"model_family", "roformer"},
                {"sample_rate", "44100"},
                {"audio_channels", "2"},
                {"segment_samples", "64"},
                {"stft_n_fft", "8"},
                {"stft_hop_length", "2"},
                {"stft_win_length", "8"},
                {"stft_normalized", "false"},
                {"stft_window", "hann"},
                {"external_normalization", "false"},
                {"sources", "[\"vocals\", \"other\"]"},
                {"num_stems", "1"},
                {"output_complement", "true"}};
    }

    static InferenceSession::Metadata toMap(const ModelMetadata& metadata)
    {
        InferenceSession::Metadata map;
        for (const auto& [key, value] : metadata)
            map[key] = value;
        return map;
    }

    static juce::AudioBuffer<float> makeNoise(int length, juce::int64 seed)
    {
        juce::Random random(seed);
        juce::AudioBuffer<float> buffer(2, length);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < length; ++i)
                buffer.setSample(c, i, random.nextFloat() * 2.0f - 1.0f);
        return buffer;
    }

    /** The largest |a[c] * gain - b[sourceChannel(c)]|. */
    static float maxError(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, float gain = 1.0f,
                          bool swapChannels = false)
    {
        float worst = 0.0f;
        for (int c = 0; c < a.getNumChannels(); ++c)
            for (int i = 0; i < a.getNumSamples(); ++i)
                worst =
                    juce::jmax(worst, std::abs(a.getSample(c, i) * gain - b.getSample(swapChannels ? 1 - c : c, i)));
        return worst;
    }

    void runTest() override
    {
        beginTest("Unblend source names map to stems, in the model's order");
        {
            expect(stemFromSourceName("vocals") == Stem::vocals);
            expect(stemFromSourceName(" Drums ") == Stem::drums);
            expect(stemFromSourceName("piano") == Stem::piano);
            expect(!stemFromSourceName("kazoo").has_value());

            const auto sw = ModelCatalogue::getRoFormerParameters("bs-roformer-sw");
            expect(sw.has_value());
            std::vector<Stem> stems;
            expect(sw->getStems(stems).wasOk());
            expect(stems ==
                   std::vector<Stem>{Stem::bass, Stem::drums, Stem::other, Stem::vocals, Stem::guitar, Stem::piano});

            // A vocal model emits vocals; its "other" complement is the instrumental.
            for (const auto* id : {"bs-roformer-anvuew", "melband-roformer-kim"})
            {
                const auto vocal = ModelCatalogue::getRoFormerParameters(id);
                expect(vocal.has_value());
                expect(vocal->getStems(stems).wasOk());
                expect(stems == std::vector<Stem>{Stem::vocals, Stem::instrumental});
            }

            auto unknown = smallParameters(6, false);
            unknown.sources[4] = "kazoo";
            expect(unknown.getStems(stems).failed());
            expect(unknown.validate().failed());
        }

        beginTest("Unblend metadata configures the separator; unsupported settings fail");
        {
            RoFormerParameters p;
            p.sources = {"vocals"};
            const auto applied = p.applyMetadata(toMap(smallMetadata()));
            expect(applied.wasOk(), applied.getErrorMessage());
            expectEquals(p.fftSize, 8);
            expectEquals(p.hopSize, 2);
            expectEquals(p.winLength, 8);
            expectEquals(p.segmentSamples, 64);
            expectEquals(p.numStems, 1);
            expect(p.outputComplement);
            expect(!p.normalized);
            expectEquals(static_cast<int>(p.sources.size()), 2);
            expectEquals(p.getNumBins(), 5);
            expectEquals(p.getNumFrames(), 33);

            const auto failsWith = [this](const char* key, const char* value)
            {
                auto metadata = toMap(smallMetadata());
                metadata[key] = value;
                RoFormerParameters q;
                expect(q.applyMetadata(metadata).failed(), juce::String(key) + " = " + value);
            };
            failsWith("stft_window", "none");
            failsWith("external_normalization", "true");
            failsWith("model_family", "scnet");
            failsWith("stft_n_fft", "eight");
            failsWith("stft_n_fft", "6");       // not a power of two
            failsWith("stft_win_length", "4");  // != n_fft
            failsWith("segment_samples", "63"); // not a whole number of hops
            failsWith("sample_rate", "48000");
            failsWith("sources", "vocals");
            failsWith("sources", "[\"kazoo\", \"other\"]");
        }

        beginTest("Identity network: every stem equals the input, through the spectrogram and chunking");
        {
            const auto mix = makeNoise(1000, 1); // many 64-sample chunks, not a multiple of anything
            const auto params = smallParameters(6, false);
            const auto plane = static_cast<size_t>(2 * params.getNumBins() * params.getNumFrames());

            // Stem s = (s + 1) x input, so a mix-up of the [S, C, F, T] order shows.
            int calls = 0;
            auto network = [&](std::span<const float> real, std::span<const float> imag, std::vector<float>& outReal,
                               std::vector<float>& outImag, const std::atomic<bool>*)
            {
                ++calls;
                expectEquals(static_cast<int>(real.size()), static_cast<int>(plane));
                expectEquals(static_cast<int>(imag.size()), static_cast<int>(plane));
                expectEquals(static_cast<int>(outReal.size()), static_cast<int>(6 * plane));
                for (size_t s = 0; s < 6; ++s)
                    for (size_t i = 0; i < plane; ++i)
                    {
                        outReal[s * plane + i] = static_cast<float>(s + 1) * real[i];
                        outImag[s * plane + i] = static_cast<float>(s + 1) * imag[i];
                    }
                return juce::Result::ok();
            };

            RoFormerSeparator separator(params, network);
            expect(separator.getStems() ==
                   std::vector<Stem>{Stem::bass, Stem::drums, Stem::other, Stem::vocals, Stem::guitar, Stem::piano});
            std::vector<juce::AudioBuffer<float>> stems;
            double lastProgress = 0.0;
            const auto result =
                separator.separate(mix, stems, nullptr, [&lastProgress](double p) { lastProgress = p; });
            expect(result.wasOk(), result.getErrorMessage());
            expect(calls > 10);
            expectEquals(lastProgress, 1.0);
            expectEquals(static_cast<int>(stems.size()), 6);
            for (size_t s = 0; s < stems.size(); ++s)
            {
                expectEquals(stems[s].getNumChannels(), 2);
                expectEquals(stems[s].getNumSamples(), mix.getNumSamples());
                expectLessThan(maxError(stems[s], mix, 1.0f / static_cast<float>(s + 1)), 1.0e-4f);
            }
        }

        beginTest("The spectrogram is planar [C, F, T]: swapping the channel planes swaps the channels");
        {
            const auto mix = makeNoise(500, 2);
            const auto params = smallParameters(1, true);
            const auto half = static_cast<size_t>(params.getNumBins() * params.getNumFrames());

            auto swap = [half](std::span<const float> real, std::span<const float> imag, std::vector<float>& outReal,
                               std::vector<float>& outImag, const std::atomic<bool>*)
            {
                for (size_t i = 0; i < half; ++i)
                {
                    outReal[i] = real[half + i];
                    outReal[half + i] = real[i];
                    outImag[i] = imag[half + i];
                    outImag[half + i] = imag[i];
                }
                return juce::Result::ok();
            };

            RoFormerSeparator separator(params, swap);
            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = separator.separate(mix, stems, nullptr, {});
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(static_cast<int>(stems.size()), 2);
            expectLessThan(maxError(stems[0], mix, 1.0f, true), 1.0e-4f);

            // The complement is mix - vocals, exactly.
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < mix.getNumSamples(); ++i)
                    expectEquals(stems[1].getSample(c, i), mix.getSample(c, i) - stems[0].getSample(c, i));
        }

        beginTest("A cancelled separation stops with the cancelled result");
        {
            RoFormerSeparator separator(smallParameters(1, true),
                                        [](std::span<const float>, std::span<const float>, std::vector<float>&,
                                           std::vector<float>&, const std::atomic<bool>*)
                                        { return juce::Result::ok(); });
            std::atomic<bool> cancel{true};
            std::vector<juce::AudioBuffer<float>> stems;
            expect(core::Job::isCancelledResult(separator.separate(makeNoise(500, 3), stems, &cancel, {})));
        }

        beginTest("InferenceSession reads a model's metadata and tensor shapes");
        {
            InferenceOptions options;
            options.preferredProvider = ExecutionProvider::cpu;
            std::unique_ptr<InferenceSession> session;
            const auto created =
                InferenceSession::create(makeIdentityRoFormerModel(2, 5, 33, smallMetadata()), options, session);
            expect(created.wasOk(), created.getErrorMessage());
            if (session != nullptr)
            {
                const auto& metadata = session->getMetadata();
                expect(metadata.count("stft_n_fft") == 1 && metadata.at("stft_n_fft") == "8");
                expect(metadata.count("sources") == 1 && metadata.at("sources") == "[\"vocals\", \"other\"]");
                expect(session->getInputNames() == std::vector<std::string>{"spec_real", "spec_imag"});
                expect(session->getOutputNames() == std::vector<std::string>{"out_spec_real", "out_spec_imag"});
                expect(session->getInputShapes() == std::vector<InferenceSession::Shape>{{1, 2, 5, 33}, {1, 2, 5, 33}});
                expect(session->getOutputShapes() ==
                       std::vector<InferenceSession::Shape>{{1, 1, 2, 5, 33}, {1, 1, 2, 5, 33}});
            }

            std::unique_ptr<InferenceSession> plain;
            expect(InferenceSession::create(makeAffineModel(), options, plain).wasOk());
            if (plain != nullptr)
                expect(plain->getMetadata().empty());
        }

        beginTest("An identity RoFormer .onnx runs end to end: vocals = mix, instrumental = silence");
        {
            InferenceOptions options;
            options.preferredProvider = ExecutionProvider::cpu;
            RoFormerParameters fallback; // everything comes from the metadata
            fallback.modelId = "identity";
            fallback.sources = {"vocals"};
            std::unique_ptr<RoFormerSeparator> separator;
            const auto created = RoFormerSeparator::create(makeIdentityRoFormerModel(2, 5, 33, smallMetadata()),
                                                           fallback, options, separator);
            expect(created.wasOk(), created.getErrorMessage());
            if (separator != nullptr)
            {
                expectEquals(separator->getParameters().segmentSamples, 64);
                expect(separator->getStems() == std::vector<Stem>{Stem::vocals, Stem::instrumental});
                const auto mix = makeNoise(700, 4);
                std::vector<juce::AudioBuffer<float>> stems;
                const auto result = separator->separate(mix, stems, nullptr, {});
                expect(result.wasOk(), result.getErrorMessage());
                expectEquals(static_cast<int>(stems.size()), 2);
                if (stems.size() == 2)
                {
                    expectLessThan(maxError(stems[0], mix), 1.0e-4f);
                    expectLessThan(stems[1].getMagnitude(0, mix.getNumSamples()), 1.0e-4f);
                }
            }

            // Metadata that contradicts the graph's shape is refused.
            auto wrong = smallMetadata();
            for (auto& [key, value] : wrong)
                if (key == "stft_n_fft" || key == "stft_win_length")
                    value = "16";
            expect(RoFormerSeparator::create(makeIdentityRoFormerModel(2, 5, 33, wrong), fallback, options, separator)
                       .failed());
            expect(separator == nullptr);
        }

        beginTest("The catalogue: SW, anvuew and Kim for ultra; pinned Unblend files");
        {
            // Fast and balanced (HT Demucs, SCNet XL) are covered by SpectrogramSeparatorTests.
            const auto fast = ModelCatalogue::getModelsFor(StemQuality::fast);
            expectEquals(static_cast<int>(fast.size()), 1);
            expectEquals(fast[0].id, ModelCatalogue::getHtDemucs().id);

            const auto ultra = ModelCatalogue::getModelsFor(StemQuality::ultra);
            expectEquals(static_cast<int>(ultra.size()), 3);
            for (const auto& model : ultra)
            {
                expect(model.url.startsWith("https://huggingface.co/Ryan5453/unblend/resolve/"));
                expect(model.url.endsWith("/" + model.fileName));
                expect(model.fileName.endsWith("_fp16.onnx"));
                expectEquals(model.sha256.length(), 64);
                expect(model.sha256.containsOnly("0123456789abcdef"));
                expect(model.sizeBytes > 100000000);
                const auto params = ModelCatalogue::getRoFormerParameters(model.id);
                expect(params.has_value(), model.id);
                if (params.has_value())
                    expect(params->validate().wasOk(), model.id);
                expect(ModelCatalogue::findModel(model.id).has_value());
            }
            expect(ModelCatalogue::getRoFormerParameters("melband-roformer-kim")->getNumFrames() == 801);
            expect(ModelCatalogue::getRoFormerParameters("bs-roformer-sw")->getNumFrames() == 1151);
            expect(ModelCatalogue::getRoFormerParameters("bs-roformer-anvuew")->getNumFrames() == 1876);

            const auto members = ModelCatalogue::getUltraVocalMembers();
            expectEquals(static_cast<int>(members.size()), 2);
            float total = 0.0f;
            for (const auto& member : members)
                total += member.weight;
            expectWithinAbsoluteError(total, 1.0f, 1.0e-6f);

            juce::Result error = juce::Result::ok();
            ModelInfo unknown;
            unknown.id = "nobody";
            unknown.displayName = "Nobody";
            expect(ModelCatalogue::createSeparator(unknown, makeAffineModel(), {}, &error) == nullptr);
            expect(error.failed());

            // A file that isn't a RoFormer fails with a Result, not a crash.
            InferenceOptions cpu;
            cpu.preferredProvider = ExecutionProvider::cpu;
            expect(ModelCatalogue::createSeparator(ModelCatalogue::getSixStemModel(), makeAffineModel(), cpu, &error) ==
                   nullptr);
            expect(error.failed());
        }

        beginTest("The catalogue runs the RoFormers on the CPU (large-model options) and Kim_Vocal_2 on Core ML");
        {
            for (const auto& model : {ModelCatalogue::getSixStemModel(), ModelCatalogue::getBsRoFormerAnvuew(),
                                      ModelCatalogue::getMelBandRoFormerKim()})
            {
                const auto options = ModelCatalogue::getInferenceOptions(model.id);
                expect(options.preferredProvider == ExecutionProvider::cpu, model.id);
                expect(!options.useCpuMemoryArena, model.id);
                expect(options.useDeviceAllocatorForInitializers, model.id);
                expectEquals(options.interOpThreads, 1);
                expect(options.cpuThreads >= 1 && options.cpuThreads <= 6, model.id);
            }

            const auto kim = ModelCatalogue::getInferenceOptions(ModelCatalogue::getKimVocal2().id);
            expect(kim.preferredProvider == defaultExecutionProvider);
#if JUCE_MAC
            expect(kim.preferredProvider == ExecutionProvider::coreml);
#endif
            expect(kim.useCpuMemoryArena);
            expect(!kim.useDeviceAllocatorForInitializers);

            const auto threads = getRecommendedCpuThreads();
            expect(threads >= 1 && threads <= 6);
        }

        beginTest("The catalogue describes a model's rate and stems without loading it");
        {
            double rate = 0.0;
            std::vector<Stem> stems;
            expect(ModelCatalogue::describeModel(ModelCatalogue::getSixStemModel(), rate, stems).wasOk());
            expectWithinAbsoluteError(rate, 44100.0, 1.0e-9);
            expect(stems ==
                   std::vector<Stem>{Stem::bass, Stem::drums, Stem::other, Stem::vocals, Stem::guitar, Stem::piano});

            expect(ModelCatalogue::describeModel(ModelCatalogue::getMelBandRoFormerKim(), rate, stems).wasOk());
            expect(stems == std::vector<Stem>{Stem::vocals, Stem::instrumental});

            expect(ModelCatalogue::describeModel(ModelCatalogue::getKimVocal2(), rate, stems).wasOk());
            expect(stems == std::vector<Stem>{Stem::vocals, Stem::instrumental});

            ModelInfo unknown;
            unknown.id = "nobody";
            unknown.displayName = "Nobody";
            expect(ModelCatalogue::describeModel(unknown, rate, stems).failed());
        }

        beginTest("Ultra runs only the models the wanted stems need, none with TTA");
        {
            const auto sw = ModelCatalogue::getSixStemModel().id;
            const auto anvuew = ModelCatalogue::getBsRoFormerAnvuew().id;
            const auto kim = ModelCatalogue::getMelBandRoFormerKim().id;
            const auto idsFor = [](const std::vector<Stem>& wanted)
            {
                juce::StringArray ids;
                for (const auto& member : ModelCatalogue::getPipelineFor(StemQuality::ultra, wanted))
                    ids.add(member.model.id);
                return ids;
            };
            const auto stemsFor = [this](const std::vector<Stem>& wanted)
            {
                std::vector<Stem> stems;
                const auto described =
                    ModelCatalogue::describePipeline(ModelCatalogue::getPipelineFor(StemQuality::ultra, wanted), stems);
                expect(described.wasOk(), described.getErrorMessage());
                return stems;
            };

            // Everything (or nothing said): all three, SW first.
            const juce::StringArray all{sw, anvuew, kim};
            expect(idsFor({}) == all);
            expect(idsFor({Stem::vocals, Stem::drums, Stem::bass, Stem::other, Stem::guitar, Stem::piano,
                           Stem::instrumental}) == all);
            expect(idsFor({Stem::instrumental, Stem::piano}) == all);
            expect(stemsFor({}) == std::vector<Stem>{Stem::bass, Stem::drums, Stem::other, Stem::guitar, Stem::piano,
                                                     Stem::vocals, Stem::instrumental});

            // Vocals and instrumental: the vocal ensemble alone (SW's vocals weigh 0).
            const juce::StringArray vocalsOnly{anvuew, kim};
            expect(idsFor({Stem::vocals, Stem::instrumental}) == vocalsOnly);
            expect(idsFor({Stem::vocals}) == vocalsOnly);
            expect(idsFor({Stem::instrumental}) == vocalsOnly);
            expect(stemsFor({Stem::vocals, Stem::instrumental}) == std::vector<Stem>{Stem::vocals, Stem::instrumental});

            // Drums, bass and other: SW alone, and its vocals aren't among the outputs.
            const juce::StringArray sixStemOnly{sw};
            expect(idsFor({Stem::drums, Stem::bass, Stem::other}) == sixStemOnly);
            expect(idsFor({Stem::drums}) == sixStemOnly);
            expect(idsFor({Stem::guitar, Stem::piano}) == sixStemOnly);
            expect(stemsFor({Stem::drums, Stem::bass, Stem::other}) ==
                   std::vector<Stem>{Stem::bass, Stem::drums, Stem::other, Stem::guitar, Stem::piano});

            // Both: all three.
            expect(idsFor({Stem::vocals, Stem::drums}) == all);

            // No test-time augmentation anywhere; SW never contributes vocals.
            for (const auto quality : {StemQuality::fast, StemQuality::balanced, StemQuality::ultra})
                for (const auto& member : ModelCatalogue::getPipelineFor(quality))
                {
                    expect(!member.testTimeAugmentation, member.model.id);
                    if (member.model.id == sw)
                        for (const auto& [stem, weight] : member.weights)
                            if (stem == Stem::vocals)
                                expectWithinAbsoluteError(weight, 0.0f, 0.0f);
                }

            // Fast and balanced ignore the wanted stems: one model each.
            expectEquals(static_cast<int>(ModelCatalogue::getPipelineFor(StemQuality::fast, {Stem::drums}).size()), 1);
            expectEquals(static_cast<int>(ModelCatalogue::getPipelineFor(StemQuality::balanced, {Stem::vocals}).size()),
                         1);
        }

        beginTest("The catalogue chunks every RoFormer as Unblend does: a quarter overlap, triangular weight");
        {
            for (const auto& model : {ModelCatalogue::getSixStemModel(), ModelCatalogue::getBsRoFormerAnvuew(),
                                      ModelCatalogue::getMelBandRoFormerKim()})
            {
                const auto params = ModelCatalogue::getRoFormerParameters(model.id);
                expect(params.has_value(), model.id);
                if (!params.has_value())
                    continue;
                expectWithinAbsoluteError(params->splitOverlap, 0.25, 1.0e-12);
                expect(params->chunkWindow == ChunkWindow::triangular, model.id);
                expect(params->validate().wasOk(), model.id);
                // int(L * 0.75), as unblend/apply.py computes the stride.
                expectEquals(params->getStep(), static_cast<int>(static_cast<double>(params->segmentSamples) * 0.75));
            }
            expectEquals(ModelCatalogue::getRoFormerParameters("bs-roformer-sw")->getStep(), 441600);
            expectEquals(ModelCatalogue::getRoFormerParameters("bs-roformer-anvuew")->getStep(), 720000);
            expectEquals(ModelCatalogue::getRoFormerParameters("melband-roformer-kim")->getStep(), 264600);

            // A third fewer model calls than MSST's num_overlap 2 for a 4:42 track at 44.1 kHz.
            const auto sw = *ModelCatalogue::getRoFormerParameters("bs-roformer-sw");
            ChunkSettings unblend;
            unblend.chunkLength = sw.segmentSamples;
            unblend.numOverlap = 1;
            unblend.stepLength = sw.getStep();
            ChunkSettings msst;
            msst.chunkLength = sw.segmentSamples;
            msst.numOverlap = 2;
            const auto length = static_cast<int>(282.0 * 44100.0);
            const auto fewer = ChunkedRunner(unblend).getNumChunks(length);
            const auto more = ChunkedRunner(msst).getNumChunks(length);
            logMessage("BS-RoFormer SW, 4:42: " + juce::String(fewer) + " chunks (was " + juce::String(more) + ")");
            expectLessThan(fewer * 4, more * 3);

            // Out of range overlaps are refused.
            auto wrong = sw;
            wrong.splitOverlap = 1.0;
            expect(wrong.validate().failed());
            wrong.splitOverlap = -0.1;
            expect(wrong.validate().failed());
        }

        beginTest("From the playhead: separateFrom() writes every sample once, identical to separateStream()");
        {
            const auto mix = makeNoise(3001, 5);
            for (const auto variant : {0, 1, 2, 3})
            {
                // MSST's num_overlap 2 with its fade, and the catalogue's Unblend chunking (a step of
                // 48 that doesn't divide the 64-sample chunk, triangular weight).
                const bool complement = (variant & 1) != 0;
                auto params = smallParameters(complement ? 1 : 6, complement);
                if ((variant & 2) != 0)
                {
                    params.splitOverlap = 0.25;
                    params.chunkWindow = ChunkWindow::triangular;
                    expectEquals(params.getStep(), 48);
                }
                const auto plane = static_cast<size_t>(2 * params.getNumBins() * params.getNumFrames());
                const auto numStems = static_cast<size_t>(params.numStems);
                // Non-linear in the spectrum, so a wrong join shows.
                auto network = [plane, numStems](std::span<const float> real, std::span<const float> imag,
                                                 std::vector<float>& outReal, std::vector<float>& outImag,
                                                 const std::atomic<bool>*)
                {
                    for (size_t s = 0; s < numStems; ++s)
                        for (size_t i = 0; i < plane; ++i)
                        {
                            outReal[s * plane + i] = std::tanh(real[i] * static_cast<float>(s + 1));
                            outImag[s * plane + i] = 0.5f * imag[i] * std::abs(real[i]);
                        }
                    return juce::Result::ok();
                };

                RoFormerSeparator separator(params, network);
                expect(separator.canSeparateFrom());
                std::vector<juce::AudioBuffer<float>> expected;
                expect(separator.separate(mix, expected, nullptr, {}).wasOk());

                const auto length = mix.getNumSamples();
                for (const auto firstSample : {0, 1, 700, 1500, 2999})
                {
                    std::vector<juce::AudioBuffer<float>> got(expected.size(), juce::AudioBuffer<float>(2, length));
                    std::vector<int> times(static_cast<size_t>(length), 0);
                    const Separator::MixRangeReader read =
                        [&mix, length](juce::AudioBuffer<float>& dest, int destStart, int position, int count)
                    {
                        for (int c = 0; c < 2; ++c)
                            for (int i = 0; i < count; ++i)
                                dest.setSample(c, destStart + i,
                                               position + i < length ? mix.getSample(c, position + i) : 0.0f);
                        return juce::Result::ok();
                    };
                    const Separator::StemRangeWriter write =
                        [&got, &times](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int position,
                                       int count)
                    {
                        for (size_t s = 0; s < got.size(); ++s)
                            for (int c = 0; c < 2; ++c)
                                got[s].copyFrom(c, position, blocks[s], c, start, count);
                        for (int i = 0; i < count; ++i)
                            ++times[static_cast<size_t>(position + i)];
                        return juce::Result::ok();
                    };
                    const auto result = separator.separateFrom(length, firstSample, read, write, nullptr, {});
                    expect(result.wasOk(), result.getErrorMessage());

                    int notOnce = 0, different = 0;
                    for (const auto t : times)
                        if (t != 1)
                            ++notOnce;
                    for (size_t s = 0; s < got.size(); ++s)
                        for (int c = 0; c < 2; ++c)
                            for (int i = 0; i < length; ++i)
                                if (!juce::exactlyEqual(got[s].getSample(c, i), expected[s].getSample(c, i)))
                                    ++different;
                    expectEquals(notOnce, 0);
                    expectEquals(different, 0);
                }
            }
        }
    }
};

static RoFormerSeparatorTests roFormerSeparatorTests;

} // namespace gedit::ai
