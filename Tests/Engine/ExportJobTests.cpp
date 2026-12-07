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

    static model::Clip clip(double srcStart, double srcEnd, double startBeats, float gainDb = 0.0f)
    {
        model::Clip c;
        c.sourceStartSeconds = srcStart;
        c.sourceEndSeconds = srcEnd;
        c.timelineStartBeats = startBeats;
        c.gainDb = gainDb;
        return c;
    }

    /** 120 BPM; clips cover beats 0..4 and 6..10. */
    static std::shared_ptr<const ArrangementSnapshot> makeSnapshot(float gainDb = 0.0f)
    {
        return ArrangementSnapshot::create({clip(0.5, 2.5, 0.0, gainDb), clip(4.0, 6.0, 6.0, gainDb)},
                                           model::BeatGrid(120.0), {});
    }

    ExportRequest makeRequest(const juce::File& source, const juce::File& target, Format format, int bitDepth,
                              double rate = 0.0, float gainDb = 0.0f) const
    {
        ExportRequest r;
        r.snapshot = makeSnapshot(gainDb);
        r.sourceFile = source;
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
            expect(OfflineRenderer::render(*makeSnapshot(), &src, settings, expected).wasOk());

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
