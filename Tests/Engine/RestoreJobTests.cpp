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

#include "Engine/RestoreJob.h"

#include "Engine/RestoreAudition.h"
#include "Engine/RestorePreviewJob.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"
#include "IO/ContentHash.h"

#include "../IO/Detail/TestHelpers.h"

#include <algorithm>
#include <cmath>

namespace gedit::engine
{

namespace
{
/** Halves the audio (or, as a difference, outputs the other half). Streams in awkward, varying
    blocks, as a real processor might. */
class FakeRestoreProcessing final : public RestoreProcessing
{
public:
    explicit FakeRestoreProcessing(int& madeCount) { ++madeCount; }

    juce::Result process(const RestoreRead& read, const RestoreWrite& write, juce::int64 totalSamples,
                         const RestoreKeepGoing& keepGoing) override
    {
        juce::Random random(7);
        juce::AudioBuffer<float> block(2, 3000);
        for (juce::int64 position = 0; position < totalSamples;)
        {
            const auto count =
                static_cast<int>(std::min<juce::int64>(totalSamples - position, 1 + random.nextInt(3000)));
            if (const auto r = read(block, position, count); r.failed())
                return r;
            block.applyGain(0, count, 0.5f);
            if (const auto w = write(block, position, count); w.failed())
                return w;
            position += count;
            if (!keepGoing(static_cast<float>(static_cast<double>(position) / static_cast<double>(totalSamples))))
                return juce::Result::fail("Stopped.");
        }
        return juce::Result::ok();
    }

    juce::Result processRegion(juce::AudioBuffer<float>& audio) override
    {
        audio.applyGain(0.5f);
        return juce::Result::ok();
    }

    void setOutputDifference(bool) override {}
};

juce::ValueTree makeSettings(double strength)
{
    juce::ValueTree tree("Restoration");
    juce::ValueTree declick("declick");
    declick.setProperty("enabled", true, nullptr);
    declick.setProperty("strength", strength, nullptr);
    tree.appendChild(declick, nullptr);
    tree.setProperty("outputTrimDb", 0.0, nullptr);
    return tree;
}
} // namespace

class RestoreJobTests : public juce::UnitTest
{
public:
    RestoreJobTests() : juce::UnitTest("RestoreJob", "GEdit") {}

    io::AudioFormats formats;

    void runTest() override
    {
        beginTest("The cache key is deterministic and follows the settings");
        {
            // Keep the strings alive: toUTF8() points into them.
            const juce::String text("some audio"), otherText("other audio");
            const auto data = text.toUTF8();
            const auto hash = io::ContentHash::ofData(data.getAddress(), data.sizeInBytes());
            const auto otherData = otherText.toUTF8();
            const auto otherHash = io::ContentHash::ofData(otherData.getAddress(), otherData.sizeInBytes());

            const auto key = RestoreJob::getCacheKey(hash, makeSettings(0.5));
            expectEquals(key, RestoreJob::getCacheKey(hash, makeSettings(0.5)));
            expect(key.startsWith(hash.toString() + "-"));
            expectEquals(key.length(), hash.toString().length() + 17);
            expect(key.fromLastOccurrenceOf("-", false, false).containsOnly("0123456789abcdef"));
            expect(key != RestoreJob::getCacheKey(hash, makeSettings(0.6)));
            expect(key != RestoreJob::getCacheKey(otherHash, makeSettings(0.5)));
            expect(key != RestoreJob::getCacheKey(hash, makeSettings(0.5), "fake"));
            expect(key != RestoreJob::getCacheKey(hash, juce::ValueTree("Restoration")));
        }

        io::TestDirectory folder;
        const double rate = 44100.0;
        const int length = 44100 + 321;
        const auto source = folder.getChild("old record.wav");
        {
            io::AudioExportSettings settings;
            settings.bitDepth = 32;
            const auto written =
                io::AudioFileWriter(formats).write(io::makeSines({440.0, 990.0}, length, rate), rate, settings, source);
            expect(written.wasOk(), written.getErrorMessage());
        }

        int made = 0;
        RestoreOptions options;
        options.cacheFolder = folder.getChild("Restored");
        options.processorId = "fake";
        options.settingsTree = makeSettings(0.5);
        options.makeProcessor = [&made](const dsp::RestorationSettings&, double, int)
        { return std::make_unique<FakeRestoreProcessing>(made); };
        RestoreRequest request{source, dsp::RestorationSettings{}};

        beginTest("A track is restored end to end into the cache, aligned and at its length");
        {
            core::JobContext context;
            const auto result = RestoreJob::restore(request, options, context);
            expect(result.result.wasOk(), result.result.getErrorMessage());
            expect(!result.fromCache);
            expectEquals(made, 1);
            expect(result.file.existsAsFile());
            expect(result.file.isAChildOf(options.cacheFolder));
            expect(result.file.getFileNameWithoutExtension() ==
                   RestoreJob::getCacheKey(*io::ContentHash::ofFile(source), options.settingsTree, "fake"));
            expect(result.settings.isEquivalentTo(options.settingsTree));
            expectWithinAbsoluteError(result.lengthSeconds, static_cast<double>(length) / rate, 1e-9);
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1e-9);

            io::DecodedAudio original, restored;
            expect(io::AudioDecoder(formats).decode(source, 0.0, original).wasOk());
            expect(io::AudioDecoder(formats).decode(result.file, 0.0, restored).wasOk());
            expectEquals(restored.buffer.getNumSamples(), original.buffer.getNumSamples());
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < length; ++i)
                    worst = juce::jmax(
                        worst, std::abs(restored.buffer.getSample(ch, i) - 0.5f * original.buffer.getSample(ch, i)));
            expectLessThan(worst, 1.0e-6f);
            // Nothing but the restored file is left in the cache (no temporary files).
            expectEquals(options.cacheFolder.getNumberOfChildFiles(juce::File::findFilesAndDirectories), 1);
        }

        beginTest("A repeat restore reuses the cached file");
        {
            core::JobContext context;
            const auto result = RestoreJob::restore(request, options, context);
            expect(result.result.wasOk());
            expect(result.fromCache);
            expectEquals(made, 1);
        }

        beginTest("Other settings make another file; a cancelled restore leaves nothing behind");
        {
            auto other = options;
            other.settingsTree = makeSettings(0.9);
            core::JobContext context;
            context.cancel();
            const auto result = RestoreJob::restore(request, other, context);
            expect(core::Job::isCancelledResult(result.result));
            expect(result.file == juce::File());
            expectEquals(options.cacheFolder.getNumberOfChildFiles(juce::File::findFilesAndDirectories), 1);
        }

        beginTest("A missing source fails clearly");
        {
            core::JobContext context;
            const auto result = RestoreJob::restore({folder.getChild("gone.wav"), {}}, options, context);
            expect(result.result.failed());
            expect(!core::Job::isCancelledResult(result.result));
        }

        beginTest("A preview renders the region level-matched, and the audition switches versions in place");
        {
            RestorePreviewRequest previewRequest;
            previewRequest.audioFile = source;
            previewRequest.startSeconds = 0.5;
            previewRequest.lengthSeconds = 0.25;
            RestorePreviewOptions previewOptions;
            previewOptions.makeProcessor = options.makeProcessor;
            core::JobContext context;
            const auto preview = RestorePreviewJob::render(previewRequest, previewOptions, context);
            expect(preview.result.wasOk(), preview.result.getErrorMessage());
            const auto& audio = *preview.audio;
            expectEquals(audio.getLength(), juce::roundToInt(0.25 * rate));
            expectWithinAbsoluteError(audio.startSeconds, 0.5, 1.0e-4);
            // Halved by the fake, then made as loud as the original again.
            expectWithinAbsoluteError(audio.levelMatchDb, 6.0206f, 0.01f);
            expectLessThan(io::maxDifference(audio.restored, 0, audio.original, 0, audio.getLength()), 1.0e-4f);
            expectEquals(audio.difference.getNumSamples(), audio.getLength());

            auto versionSwitch = RestoreAudition::makeSwitch(RestoreVersion::original);
            RestoreAudition audition(preview.audio, versionSwitch);
            expect(audition.isLooping());
            juce::AudioBuffer<float> block(2, 256);
            audition.setNextReadPosition(audio.getLength() - 100); // wraps round
            audition.getNextAudioBlock(juce::AudioSourceChannelInfo(block));
            expectEquals(audition.getNextReadPosition(), static_cast<juce::int64>(156));
            expectWithinAbsoluteError(block.getSample(0, 0), audio.original.getSample(0, audio.getLength() - 100),
                                      1.0e-6f);
            expectWithinAbsoluteError(block.getSample(0, 100), audio.original.getSample(0, 0), 1.0e-6f);

            RestoreAudition::setVersion(versionSwitch, RestoreVersion::difference);
            audition.getNextAudioBlock(juce::AudioSourceChannelInfo(block)); // the crossfade
            audition.getNextAudioBlock(juce::AudioSourceChannelInfo(block));
            expectEquals(audition.getNextReadPosition(), static_cast<juce::int64>(156 + 512));
            expectWithinAbsoluteError(block.getSample(1, 10), audio.difference.getSample(1, 156 + 256 + 10), 1.0e-6f);
        }

        beginTest("Level matching");
        {
            const auto loud = io::makeSines({440.0, 440.0}, 4410, rate, 0.5f);
            const auto quiet = io::makeSines({440.0, 440.0}, 4410, rate, 0.25f);
            expectWithinAbsoluteError(RestorePreviewJob::getLevelMatchDb(loud, quiet), 6.0206f, 0.01f);
            expectWithinAbsoluteError(RestorePreviewJob::getLevelMatchDb(quiet, loud), -6.0206f, 0.01f);
            juce::AudioBuffer<float> silence(2, 4410);
            silence.clear();
            expectEquals(RestorePreviewJob::getLevelMatchDb(loud, silence), 0.0f);
            const auto tiny = io::makeSines({440.0, 440.0}, 4410, rate, 0.0001f);
            expectEquals(RestorePreviewJob::getLevelMatchDb(loud, tiny), 12.0f);
        }
    }
};

static RestoreJobTests restoreJobTests;

} // namespace gedit::engine
