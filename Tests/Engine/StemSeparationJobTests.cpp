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

#include "Engine/StemSeparationJob.h"

#include "AI/Separation/Separator.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../IO/Detail/TestHelpers.h"

namespace gedit::engine
{

namespace
{
/** Vocals = 0.3 x the mix, instrumental = the rest, at 44.1 kHz. */
class FakeSeparator final : public ai::Separator
{
public:
    juce::String getModelId() const override { return "fake"; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<ai::Stem> getStems() const override { return {ai::Stem::vocals, ai::Stem::instrumental}; }
    juce::String getProviderDescription() const override { return "Fake"; }

    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>*, const Progress& progress) override
    {
        stems.assign(2, {});
        stems[0].makeCopyOf(mix);
        stems[0].applyGain(0.3f);
        stems[1].makeCopyOf(mix);
        stems[1].applyGain(0.7f);
        if (progress)
            progress(1.0);
        return juce::Result::ok();
    }
};
} // namespace

class StemSeparationJobTests : public juce::UnitTest
{
public:
    StemSeparationJobTests() : juce::UnitTest("StemSeparationJob", "GEdit") {}

    io::AudioFormats formats;

    juce::Result decode(const juce::File& file, io::DecodedAudio& audio)
    {
        return io::AudioDecoder(formats).decode(file, 0.0, audio);
    }

    void runTest() override
    {
        io::TestDirectory folder;
        const double sourceRate = 48000.0;
        const int length = 48000 + 123;
        const auto source = folder.getChild("mix.wav");
        {
            io::AudioExportSettings settings;
            settings.bitDepth = 32;
            const auto written = io::AudioFileWriter(formats).write(io::makeSines({440.0, 1250.0}, length, sourceRate),
                                                                    sourceRate, settings, source);
            expect(written.wasOk(), written.getErrorMessage());
        }

        int separatorsMade = 0;
        StemSeparationOptions options;
        options.cacheFolder = folder.getChild("Stems");
        options.modelId = "fake";
        options.makeSeparator = [&separatorsMade](ai::StemQuality, std::unique_ptr<ai::Separator>& separator)
        {
            ++separatorsMade;
            separator = std::make_unique<FakeSeparator>();
            return juce::Result::ok();
        };

        beginTest("Stems are written at the source's rate and length and sum to it");
        {
            core::JobContext context;
            const auto result = StemSeparationJob::separate({source, ai::StemQuality::fast, {}}, options, context);
            expect(result.result.wasOk(), result.result.getErrorMessage());
            expectEquals(static_cast<int>(result.stems.size()), 2);
            expect(result.stems[0].stem == ai::Stem::vocals);
            expect(result.stems[1].stem == ai::Stem::instrumental);
            expectEquals(result.stems[0].file.getFileName(), juce::String("vocals.wav"));
            expect(result.stems[0].file.getParentDirectory().getParentDirectory() == options.cacheFolder);
            expectEquals(context.getProgress(), 1.0);

            io::DecodedAudio mix, vocals, instrumental;
            expect(decode(source, mix).wasOk());
            expect(decode(result.stems[0].file, vocals).wasOk());
            expect(decode(result.stems[1].file, instrumental).wasOk());
            for (const auto* stem : {&vocals, &instrumental})
            {
                expectEquals(stem->sampleRate, sourceRate);
                expectEquals(stem->buffer.getNumSamples(), length);
            }

            float nullError = 0.0f, alignError = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < length; ++i)
                {
                    const auto in = mix.buffer.getSample(c, i);
                    const auto v = vocals.buffer.getSample(c, i);
                    nullError = std::max(nullError, std::abs(v + instrumental.buffer.getSample(c, i) - in));
                    if (i > 1000 && i < length - 1000)
                        alignError = std::max(alignError, std::abs(v - 0.3f * in));
                }
            expectLessThan(nullError, 1.0e-6f);
            expectLessThan(alignError, 1.0e-3f); // through 48k -> 44.1k -> 48k, still in place
        }

        beginTest("A repeat run reuses the cached stems");
        {
            core::JobContext context;
            const auto result =
                StemSeparationJob::separate({source, ai::StemQuality::fast, {ai::Stem::vocals}}, options, context);
            expect(result.result.wasOk());
            expectEquals(static_cast<int>(result.stems.size()), 1);
            expectEquals(separatorsMade, 1);
        }

        beginTest("Stems the model can't make fail clearly");
        {
            core::JobContext context;
            const auto result =
                StemSeparationJob::separate({source, ai::StemQuality::fast, {ai::Stem::drums}}, options, context);
            expect(result.result.failed());
            expect(result.result.getErrorMessage().contains("Drums"));
            expect(result.stems.empty());
        }

        beginTest("A cancelled job reports cancellation");
        {
            core::JobContext context;
            context.cancel();
            auto cancelledOptions = options;
            cancelledOptions.cacheFolder = folder.getChild("Other");
            const auto result =
                StemSeparationJob::separate({source, ai::StemQuality::fast, {}}, cancelledOptions, context);
            expect(core::Job::isCancelledResult(result.result));
        }

        // A real separation with the downloaded model, only when asked for:
        // GEDIT_STEMS_E2E=/path/to/track.wav GEditTests
        if (const auto e2e = juce::SystemStats::getEnvironmentVariable("GEDIT_STEMS_E2E", {}); e2e.isNotEmpty())
            runEndToEnd(juce::File(e2e));
    }

    void runEndToEnd(const juce::File& track)
    {
        beginTest("End to end on " + track.getFileName());

        juce::String provider;
        StemSeparationOptions options;
        options.cacheFolder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("GEditStemsE2E");
        options.cacheFolder.deleteRecursively();
        options.modelId = "mdx-kim-vocal-2";
        options.makeSeparator = [&provider](ai::StemQuality quality, std::unique_ptr<ai::Separator>& separator)
        {
            const auto made = StemSeparationJob::makeCatalogueSeparator(quality, separator);
            if (separator != nullptr)
                provider = separator->getProviderDescription();
            return made;
        };

        core::JobContext context;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto result = StemSeparationJob::separate({track, ai::StemQuality::ultra, {}}, options, context);
        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        expect(result.result.wasOk(), result.result.getErrorMessage());
        if (result.result.failed())
            return;

        io::DecodedAudio mix, vocals, instrumental;
        expect(decode(track, mix).wasOk());
        expect(decode(result.stems[0].file, vocals).wasOk());
        expect(decode(result.stems[1].file, instrumental).wasOk());
        expectEquals(vocals.buffer.getNumSamples(), mix.buffer.getNumSamples());
        expectEquals(instrumental.buffer.getNumSamples(), mix.buffer.getNumSamples());

        float nullError = 0.0f;
        double vocalEnergy = 0.0, mixEnergy = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < mix.buffer.getNumSamples(); ++i)
            {
                const auto in = mix.buffer.getSample(c, i);
                const auto v = vocals.buffer.getSample(c, i);
                nullError = std::max(nullError, std::abs(v + instrumental.buffer.getSample(c, i) - in));
                vocalEnergy += static_cast<double>(v) * v;
                mixEnergy += static_cast<double>(in) * in;
            }

        logMessage("E2E: " + juce::String(mix.buffer.getNumSamples() / mix.sampleRate, 1) + " s of audio at " +
                   juce::String(mix.sampleRate) + " Hz separated in " + juce::String(seconds, 1) + " s on " + provider +
                   "; null-sum max error " + juce::String(nullError) + "; vocals " +
                   juce::String(10.0 * std::log10(vocalEnergy / juce::jmax(1.0e-12, mixEnergy)), 1) +
                   " dB re mix; stems in " + result.stems[0].file.getParentDirectory().getFullPathName());
        expectLessThan(nullError, 1.0e-5f);
    }
};

static StemSeparationJobTests stemSeparationJobTests;

} // namespace gedit::engine
