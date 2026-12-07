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

#include "Engine/ExportJob.h"

#include "Core/Jobs/JobQueue.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../IO/Detail/TestHelpers.h"

#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::engine
{

class ExportJobTests : public juce::UnitTest
{
public:
    ExportJobTests() : juce::UnitTest("ExportJob", "GEdit") {}

    using Format = io::AudioExportSettings::Format;
    static constexpr double sourceRate = 48000.0;

    static const juce::Uuid& sourceId(int index)
    {
        static const std::array<juce::Uuid, 2> ids{juce::Uuid(), juce::Uuid()};
        return ids[static_cast<size_t>(index)];
    }

    static model::Clip clip(double srcStart, double srcEnd, double startBeats, float gainDb = 0.0f, int source = 0)
    {
        model::Clip c;
        c.sourceId = sourceId(source);
        c.sourceStartSeconds = srcStart;
        c.sourceEndSeconds = srcEnd;
        c.timelineStartBeats = startBeats;
        c.gainDb = gainDb;
        return c;
    }

    /** 120 BPM, one track playing `source`; clips cover beats 0..4 and 6..10. */
    static std::shared_ptr<const ArrangementSnapshot> makeSnapshot(const juce::File& source, float gainDb = 0.0f)
    {
        model::Track track;
        track.clips = {clip(0.5, 2.5, 0.0, gainDb), clip(4.0, 6.0, 6.0, gainDb)};
        return ArrangementSnapshot::create({model::Source{sourceId(0), source, 8.0, 120.0, 0.0}}, {track},
                                           model::BeatGrid(120.0), {});
    }

    ExportRequest makeRequest(const juce::File& source, const juce::File& target, Format format, int bitDepth,
                              double rate = 0.0, float gainDb = 0.0f) const
    {
        ExportRequest r;
        r.snapshot = makeSnapshot(source, gainDb);
        r.range = OfflineRenderer::getArrangementRange(*r.snapshot);
        r.settings.format = format;
        r.settings.bitDepth = bitDepth;
        r.settings.sampleRate = rate;
        r.target = target;
        return r;
    }

    juce::Result runJob(ExportJob& job, core::JobContext& context) { return job.run(context); }

    io::DecodedAudio decode(const juce::File& file)
    {
        io::DecodedAudio d;
        const auto r = io::AudioDecoder(*formats).decode(file, 0.0, d);
        expect(r.wasOk(), r.getErrorMessage());
        return d;
    }

    void runTest() override
    {
        // Created here rather than with the test object, which is constructed before JUCE is initialised.
        formats = std::make_unique<io::AudioFormats>();
        runExportTests();
        formats.reset();
    }

    void runExportTests()
    {
        io::TestDirectory dir;
        const auto sourceFile = dir.getChild("source.wav");
        {
            // 8 s, 32-bit float so the decoded source is bit-exact.
            io::AudioExportSettings s;
            s.bitDepth = 32;
            const auto written = io::AudioFileWriter(*formats).write(
                io::makeSines({220.0, 330.0}, static_cast<int>(8.0 * sourceRate), sourceRate, 0.5f), sourceRate, s,
                sourceFile);
            expect(written.wasOk(), written.getErrorMessage());
        }

        beginTest("Exported file holds exactly the offline render");
        {
            const auto target = dir.getChild("float.wav");
            ExportJob job(*formats, makeRequest(sourceFile, target, Format::wav, 32));
            core::JobContext context;
            const auto r = runJob(job, context);
            expect(r.wasOk(), r.getErrorMessage());

            const auto report = job.getReport();
            expect(report->written);
            expectEquals(report->sampleRate, sourceRate);
            expectEquals(report->lengthInSamples, static_cast<juce::int64>(10 * 24000));
            expect(!report->wasClipped());
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1.0e-12);

            const auto out = decode(target);
            expectEquals(out.sampleRate, sourceRate);

            SourceAudio src;
            const auto decodedSource = decode(sourceFile);
            src.buffer = decodedSource.buffer;
            src.sampleRate = decodedSource.sampleRate;
            OfflineRenderer::Settings settings;
            settings.range = {0.0, 10.0};
            settings.sampleRate = sourceRate;
            juce::AudioBuffer<float> expected;
            const std::vector<const SourceAudio*> sources{&src};
            expect(OfflineRenderer::render(*makeSnapshot(sourceFile), sources, settings, expected).wasOk());

            expectEquals(out.buffer.getNumSamples(), expected.getNumSamples());
            expect(io::maxDifference(out.buffer, 0, expected, 0, expected.getNumSamples()) < 1.0e-7f);
            expect(io::maxDifference(out.buffer, 1, expected, 1, expected.getNumSamples()) < 1.0e-7f);
            // The gap between the clips (beats 4..6) is silent.
            expectEquals(out.buffer.getMagnitude(0, 4 * 24000 + 10, 2 * 24000 - 20), 0.0f);
        }

        beginTest("Exports at another sample rate");
        {
            const auto target = dir.getChild("441.flac");
            ExportJob job(*formats, makeRequest(sourceFile, target, Format::flac, 24, 44100.0));
            core::JobContext context;
            const auto r = runJob(job, context);
            expect(r.wasOk(), r.getErrorMessage());

            const auto out = decode(target);
            expectEquals(out.sourceSampleRate, 44100.0);
            expectEquals(out.buffer.getNumSamples(), 10 * 22050);
            expectEquals(job.getReport()->sampleRate, 44100.0);
        }

        beginTest("Exports MP3");
        {
            const auto target = dir.getChild("edit.mp3");
            auto request = makeRequest(sourceFile, target, Format::mp3, 24);
            request.settings.bitrateMode = io::AudioExportSettings::BitrateMode::vbr;
            request.settings.bitrateKbps = 192;
            request.settings.title = "Exported Title";
            ExportJob job(*formats, std::move(request));
            core::JobContext context;
            const auto r = runJob(job, context);
            expect(r.wasOk(), r.getErrorMessage());

            const auto out = decode(target);
            const auto expected = 5 * static_cast<int>(out.sourceSampleRate); // 10 beats at 120 BPM
            expectGreaterOrEqual(out.buffer.getNumSamples(), expected);
            expectLessThan(out.buffer.getNumSamples(), expected + 4096); // encoder delay and padding

            const auto report = job.getReport();
            expect(report->written);
            expect(!report->floatingPoint);
            expectEquals(report->quality, juce::String("VBR, about 190 kbps"));
            expect(report->getSummary().contains("MP3, VBR, about 190 kbps"));
        }

        beginTest("Exports the full multitrack mix");
        {
            const auto secondFile = dir.getChild("second.wav");
            io::AudioExportSettings s;
            s.bitDepth = 32;
            expect(io::AudioFileWriter(*formats)
                       .write(io::makeSines({550.0}, static_cast<int>(8.0 * sourceRate), sourceRate, 0.25f), sourceRate,
                              s, secondFile)
                       .wasOk());

            // Track 1 as in makeSnapshot; track 2 plays the second file at -6 dB, panned left; track 3
            // plays the first file again but is muted.
            model::Track first, second, muted;
            first.clips = {clip(0.5, 2.5, 0.0), clip(4.0, 6.0, 6.0)};
            second.clips = {clip(1.0, 4.0, 2.0, 0.0f, 1)};
            second.mix.volumeDb = -6.0f;
            second.mix.pan = -0.5f;
            muted.clips = {clip(0.0, 5.0, 0.0)};
            muted.mix.muted = true;
            const auto snapshot = ArrangementSnapshot::create({model::Source{sourceId(0), sourceFile, 8.0, 120.0, 0.0},
                                                               model::Source{sourceId(1), secondFile, 8.0, 120.0, 0.0}},
                                                              {first, second, muted}, model::BeatGrid(120.0), {});

            ExportRequest request;
            request.snapshot = snapshot;
            request.range = OfflineRenderer::getArrangementRange(*snapshot);
            request.settings.bitDepth = 32;
            request.target = dir.getChild("mix.wav");
            ExportJob job(*formats, request);
            core::JobContext context;
            const auto r = runJob(job, context);
            expect(r.wasOk(), r.getErrorMessage());

            const auto a = decode(sourceFile), b = decode(secondFile);
            SourceAudio audioA, audioB;
            audioA.buffer = a.buffer;
            audioA.sampleRate = a.sampleRate;
            audioB.buffer = b.buffer;
            audioB.sampleRate = b.sampleRate;
            const std::vector<const SourceAudio*> sources{&audioA, &audioB};
            OfflineRenderer::Settings settings;
            settings.range = request.range;
            settings.sampleRate = sourceRate;
            juce::AudioBuffer<float> expected;
            expect(OfflineRenderer::render(*snapshot, sources, settings, expected).wasOk());

            const auto out = decode(request.target);
            expectEquals(out.buffer.getNumSamples(), expected.getNumSamples());
            expect(io::maxDifference(out.buffer, 0, expected, 0, expected.getNumSamples()) < 1.0e-7f);
            expect(io::maxDifference(out.buffer, 1, expected, 1, expected.getNumSamples()) < 1.0e-7f);

            // In the gap of track 1 (beats 4..6) only track 2 plays: -6 dB on the left, less on the right.
            const int i = 5 * 24000;
            const auto g = juce::Decibels::decibelsToGain(-6.0f);
            expectWithinAbsoluteError(out.buffer.getSample(0, i), g * b.buffer.getSample(0, 1 * 48000 + 3 * 24000),
                                      1.0e-6f);
            expectWithinAbsoluteError(out.buffer.getSample(1, i),
                                      g * ArrangementRenderer::panGains(-0.5f).second *
                                          b.buffer.getSample(1, 1 * 48000 + 3 * 24000),
                                      1.0e-6f);
        }

        beginTest("Normalise brings the peak to the ceiling");
        {
            const auto target = dir.getChild("norm.wav");
            auto request = makeRequest(sourceFile, target, Format::wav, 32);
            request.normalise = true;
            request.normaliseCeilingDb = -0.3f;
            ExportJob job(*formats, request);
            core::JobContext context;
            expect(runJob(job, context).wasOk());

            const auto report = job.getReport();
            expect(report->normaliseGainDb > 5.0f); // the source peaks at about -6 dBFS
            expectWithinAbsoluteError(report->outputPeakDb, -0.3f, 0.001f);
            expectWithinAbsoluteError(OfflineRenderer::getPeak(decode(target).buffer),
                                      juce::Decibels::decibelsToGain(-0.3f), 1.0e-6f);
            expect(report->getSummary().contains("Normalised"));
        }

        beginTest("Clipping is reported");
        {
            const auto target = dir.getChild("hot.wav");
            ExportJob job(*formats, makeRequest(sourceFile, target, Format::wav, 16, 0.0, 12.0f));
            core::JobContext context;
            expect(runJob(job, context).wasOk());
            const auto report = job.getReport();
            expect(report->wasClipped());
            expect(report->samplesOverFullScale > 0);
            expect(report->outputPeakDb > 5.0f);
            expect(report->getSummary().contains("clipped"));

            // 32-bit float keeps the overs: reported, but not as clipping.
            ExportJob floatJob(*formats,
                               makeRequest(sourceFile, dir.getChild("hot32.wav"), Format::wav, 32, 0.0, 12.0f));
            core::JobContext floatContext;
            expect(runJob(floatJob, floatContext).wasOk());
            expect(!floatJob.getReport()->wasClipped());
            expect(floatJob.getReport()->samplesOverFullScale > 0);
        }

        beginTest("Failures leave no file");
        {
            const auto target = dir.getChild("never.aiff");
            core::JobContext context;

            ExportJob badSettings(*formats, makeRequest(sourceFile, target, Format::aiff, 32));
            auto r = runJob(badSettings, context);
            expect(r.failed() && r.getErrorMessage().isNotEmpty());

            ExportJob missingSource(*formats, makeRequest(dir.getChild("missing.wav"), target, Format::aiff, 24));
            r = runJob(missingSource, context);
            expect(r.failed() && r.getErrorMessage().isNotEmpty());

            auto emptyRange = makeRequest(sourceFile, target, Format::aiff, 24);
            emptyRange.range = {};
            ExportJob empty(*formats, emptyRange);
            expect(runJob(empty, context).failed());

            auto noSource = makeRequest(juce::File(), target, Format::aiff, 24);
            ExportJob none(*formats, noSource);
            expect(runJob(none, context).failed());

            auto emptyEdit = makeRequest(sourceFile, target, Format::aiff, 24);
            emptyEdit.snapshot = ArrangementSnapshot::create({}, {}, model::BeatGrid(120.0), {});
            ExportJob nothing(*formats, emptyEdit);
            const auto nothingResult = runJob(nothing, context);
            expect(nothingResult.failed() && nothingResult.getErrorMessage().contains("no track"));

            expect(!target.exists());
            expect(!badSettings.getReport()->written);
        }

        beginTest("A cancelled export writes nothing");
        {
            const auto target = dir.getChild("cancelled.wav");
            ExportJob job(*formats, makeRequest(sourceFile, target, Format::wav, 24));
            core::JobContext context;
            context.cancel();
            expect(core::Job::isCancelledResult(runJob(job, context)));
            expect(!target.exists());
        }

        beginTest("Runs through a JobQueue with progress and a report");
        {
            const auto target = dir.getChild("queued.wav");
            auto job = std::make_unique<ExportJob>(*formats, makeRequest(sourceFile, target, Format::wav, 24));
            const auto report = job->getReport();

            core::JobQueue queue;
            std::optional<juce::Result> result;
            std::vector<double> progress;
            queue.add(
                std::move(job), [&](const juce::Result& r) { result = r; },
                [&](double p, const juce::String&) { progress.push_back(p); });

            const auto deadline = juce::Time::getMillisecondCounter() + 20000u;
            while (!result.has_value() && juce::Time::getMillisecondCounter() < deadline)
            {
                queue.dispatchPendingCallbacks();
                juce::Thread::sleep(1);
            }

            expect(result.has_value() && result->wasOk());
            expect(report->written);
            expect(target.existsAsFile());
            expect(!progress.empty());
            expectWithinAbsoluteError(progress.back(), 1.0, 1.0e-12);
        }
    }

private:
    std::unique_ptr<io::AudioFormats> formats;
};

static ExportJobTests exportJobTests;

} // namespace gedit::engine
