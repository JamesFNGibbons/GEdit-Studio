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

#include "Engine/PeakBuildJob.h"

#include "IO/AudioFileWriter.h"
#include "IO/Peaks/PeakBuilder.h"

#include "../IO/Detail/TestHelpers.h"

#include <juce_graphics/juce_graphics.h>

namespace gedit::engine
{

class PeakBuildJobTests : public juce::UnitTest
{
public:
    PeakBuildJobTests() : juce::UnitTest("PeakBuildJob", "GEdit") {}

    void runTest() override
    {
        io::AudioFormats formats;
        io::TestDirectory dir;
        io::PeakCache cache(dir.getChild("cache"));

        // 32-bit float so the file holds exactly these samples.
        constexpr double rate = 44100.0;
        const auto buffer = io::makeSines({55.0, 440.0}, static_cast<int>(rate * 20.0), rate, 0.7f);
        const auto file = dir.getChild("tone.wav");
        io::AudioExportSettings settings;
        settings.bitDepth = 32;
        expect(io::AudioFileWriter(formats).write(buffer, rate, settings, file).wasOk());

        io::PeakBuilder expected(rate, 2, buffer.getNumSamples());
        expected.process(buffer.getArrayOfReadPointers(), buffer.getNumSamples());
        expected.finish();

        beginTest("Builds the file's peaks, publishing partial ones on the way, and caches them");
        {
            PeakBuildJob job(formats, &cache, file);
            const auto output = job.getOutput();
            int partials = 0;
            core::JobContext context(
                [&]
                {
                    if (const auto p = output->getPeaks(); p != nullptr && !p->isComplete())
                        ++partials;
                });
            const auto result = job.run(context);
            expect(result.wasOk(), result.getErrorMessage());
            expect(partials > 0);
            expect(!output->fromCache);
            expect(output->hash.has_value());

            const auto peaks = output->getPeaks();
            expect(peaks != nullptr && peaks->isComplete());
            expectEquals(peaks->getNumChannels(), 2);
            for (int level = 0; level < io::PeakData::numLevels; ++level)
                expect(peaks->getLevel(level) == expected.getData().getLevel(level));
            expect(cache.getFileFor(*output->hash).existsAsFile());
            expectWithinAbsoluteError(context.getProgress(), 1.0, 1e-9);
        }

        beginTest("A second run loads the cache, even for a renamed copy");
        {
            const auto copy = dir.getChild("renamed copy.wav");
            expect(file.copyFileTo(copy));
            PeakBuildJob job(formats, &cache, copy);
            core::JobContext context;
            expect(job.run(context).wasOk());
            expect(job.getOutput()->fromCache);
            const auto peaks = job.getOutput()->getPeaks();
            expect(peaks != nullptr && peaks->getLevel(0) == expected.getData().getLevel(0));
        }

        beginTest("Missing and non-audio files fail; cancelling is reported as such");
        {
            core::JobContext context;
            expect(PeakBuildJob(formats, &cache, dir.getChild("nope.wav")).run(context).failed());

            const auto text = dir.getChild("notes.wav");
            expect(text.replaceWithText("not audio"));
            core::JobContext textContext;
            expect(PeakBuildJob(formats, &cache, text).run(textContext).failed());

            io::PeakCache empty(dir.getChild("empty cache"));
            PeakBuildJob cancelled(formats, &empty, file);
            core::JobContext cancelledContext;
            cancelledContext.cancel();
            expect(core::Job::isCancelledResult(cancelled.run(cancelledContext)));
        }

        beginTest("The quick preview covers the whole file within the exact peaks, and isn't cached");
        {
            const auto reader = formats.createReaderFor(file);
            expect(reader != nullptr);
            io::PeakData preview;
            expect(io::PeakBuilder::readPreview(*reader, preview, nullptr, 1024).wasOk());
            expect(preview.isApproximate() && preview.isComplete());
            constexpr auto top = io::PeakData::numLevels - 1;
            const auto& exact = expected.getData();
            expectEquals(preview.getNumPeaks(top), exact.getNumPeaks(top));
            expect(preview.getLevel(0).empty());
            int outside = 0;
            for (juce::int64 p = 0; p < preview.getNumPeaks(top); ++p)
                for (int ch = 0; ch < 2; ++ch)
                    if (preview.getMin(top, p, ch) < exact.getMin(top, p, ch) ||
                        preview.getMax(top, p, ch) > exact.getMax(top, p, ch))
                        ++outside;
            expectEquals(outside, 0);

            // Drawn at any zoom (from its one level), and never written to the cache.
            io::PeakData::Column columns[4];
            preview.getColumns(0, 1.0, 0.001, columns, 4);
            expect(columns[0].valid && columns[3].valid);
            expect(cache.save(io::ContentHash::ofData("x", 1), preview).failed());
        }

        beginTest("Works without a cache");
        {
            PeakBuildJob job(formats, nullptr, file);
            core::JobContext context;
            expect(job.run(context).wasOk());
            expect(job.getOutput()->getPeaks()->isComplete());
        }
    }
};

static PeakBuildJobTests peakBuildJobTests;

//==============================================================================================
/** Issue #25's acceptance check: how long a 60-minute stereo WAV takes to show its whole waveform,
    with and without the peak cache. Not part of the normal run (it writes a ~635 MB file to a temp
    folder and deletes it afterwards); run it with `GEditTests --bench`. */
class PeakBuildBench : public juce::UnitTest
{
public:
    PeakBuildBench() : juce::UnitTest("PeakBuild 60-minute bench", "GEditBench") {}

    static constexpr double rate = 44100.0;
    static constexpr int minutes = 60;

    /** Writes a 16-bit stereo WAV of noise under a slow envelope, streamed in blocks so the test
        never holds the whole file in memory. */
    static bool writeLongWav(const juce::File& file)
    {
        const auto numFrames = static_cast<juce::uint32>(rate * 60.0 * minutes);
        const auto dataBytes = numFrames * 4;
        juce::FileOutputStream out(file);
        if (!out.openedOk())
            return false;
        out.write("RIFF", 4);
        out.writeInt(static_cast<int>(36 + dataBytes));
        out.write("WAVEfmt ", 8);
        out.writeInt(16);
        out.writeShort(1);
        out.writeShort(2);
        out.writeInt(static_cast<int>(rate));
        out.writeInt(static_cast<int>(rate) * 4);
        out.writeShort(4);
        out.writeShort(16);
        out.write("data", 4);
        out.writeInt(static_cast<int>(dataBytes));

        std::vector<std::int16_t> block(65536 * 2);
        juce::uint32 seed = 1;
        for (juce::uint32 frame = 0; frame < numFrames;)
        {
            const auto n = juce::jmin<juce::uint32>(65536, numFrames - frame);
            for (juce::uint32 i = 0; i < n; ++i)
            {
                const auto envelope = 0.55f + 0.45f * std::sin(static_cast<float>(frame + i) * 2.0e-5f);
                for (int ch = 0; ch < 2; ++ch)
                {
                    seed = seed * 1664525u + 1013904223u;
                    const auto noise = static_cast<float>(static_cast<std::int32_t>(seed)) / 2147483648.0f;
                    block[i * 2 + static_cast<juce::uint32>(ch)] =
                        static_cast<std::int16_t>(noise * envelope * 30000.0f);
                }
            }
            if (!out.write(block.data(), n * 4))
                return false;
            frame += n;
        }
        out.flush();
        return out.getStatus().wasOk();
    }

    /** What SourceThumbnails does for one paint of the whole file: columns for both channels and a
        rectangle each, into an image. Returns the milliseconds taken. */
    static double drawWhole(const io::PeakData& peaks, juce::Image& image)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        juce::Graphics g(image);
        g.setColour(juce::Colours::white);
        const auto width = image.getWidth();
        std::vector<io::PeakData::Column> columns(static_cast<size_t>(width));
        juce::RectangleList<float> rects;
        const auto rowHeight = static_cast<float>(image.getHeight()) / 2.0f;
        for (int ch = 0; ch < peaks.getNumChannels(); ++ch)
        {
            peaks.getColumns(ch, 0.0, peaks.getLengthSeconds() / width, columns.data(), width);
            const auto centre = rowHeight * (static_cast<float>(ch) + 0.5f);
            rects.clear();
            for (int i = 0; i < width; ++i)
                if (const auto& c = columns[static_cast<size_t>(i)]; c.valid)
                {
                    const auto y1 = centre - c.max * rowHeight * 0.5f, y2 = centre - c.min * rowHeight * 0.5f;
                    rects.addWithoutMerging({static_cast<float>(i), y1, 1.0f, juce::jmax(1.0f, y2 - y1)});
                }
            g.fillRectList(rects);
        }
        return juce::Time::getMillisecondCounterHiRes() - start;
    }

    void runTest() override
    {
        beginTest("A 60-minute WAV shows its whole waveform quickly");

        io::AudioFormats formats;
        io::TestDirectory dir;
        io::PeakCache cache(dir.getChild("cache"));
        const auto file = dir.getChild("hour.wav");

        auto t = juce::Time::getMillisecondCounterHiRes();
        expect(writeLongWav(file));
        logMessage("Wrote " + juce::String(file.getSize() / (1024 * 1024)) + " MB test file in " +
                   juce::String(juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - t)) + " ms");

        juce::Image image(juce::Image::ARGB, 1600, 200, true);

        // Cold: nothing cached.
        {
            PeakBuildJob job(formats, &cache, file);
            const auto output = job.getOutput();
            double firstPartialMs = -1.0, previewMs = -1.0, previewDrawMs = 0.0;
            const auto start = juce::Time::getMillisecondCounterHiRes();
            core::JobContext context(
                [&]
                {
                    const auto now = juce::Time::getMillisecondCounterHiRes() - start;
                    if (firstPartialMs < 0.0 && output->getPeaks() != nullptr)
                        firstPartialMs = now;
                    if (previewMs < 0.0)
                        if (const auto preview = output->getPreview())
                        {
                            previewMs = now;
                            previewDrawMs = drawWhole(*preview, image);
                        }
                });
            const auto result = job.run(context);
            const auto builtMs = juce::Time::getMillisecondCounterHiRes() - start;
            expect(result.wasOk(), result.getErrorMessage());
            const auto peaks = output->getPeaks();
            expect(peaks != nullptr && peaks->isComplete());
            expectWithinAbsoluteError(peaks->getLengthSeconds(), 3600.0, 0.001);
            const auto drawMs = drawWhole(*peaks, image);
            logMessage("Cold (no cache): whole-file preview after " + juce::String(juce::roundToInt(previewMs)) +
                       " ms, drawn in " + juce::String(previewDrawMs, 2) + " ms, so the whole waveform shows after " +
                       juce::String(juce::roundToInt(previewMs + previewDrawMs)) + " ms");
            expect(previewMs >= 0.0 && previewMs + previewDrawMs < 1000.0);
            logMessage("Cold (no cache): first exact partial waveform after " +
                       juce::String(juce::roundToInt(firstPartialMs)) +
                       " ms; whole file read, peaks built and cached in " + juce::String(juce::roundToInt(builtMs)) +
                       " ms; drawing the whole hour at 1600 px took " + juce::String(drawMs, 2) + " ms; total " +
                       juce::String(juce::roundToInt(builtMs + drawMs)) + " ms");
            logMessage("Cache file: " + juce::String(cache.getFileFor(*output->hash).getSize() / (1024.0 * 1024.0), 1) +
                       " MB");
        }

        // Warm: the second load of the same file.
        {
            PeakBuildJob job(formats, &cache, file);
            core::JobContext context;
            const auto start = juce::Time::getMillisecondCounterHiRes();
            expect(job.run(context).wasOk());
            const auto loadMs = juce::Time::getMillisecondCounterHiRes() - start;
            expect(job.getOutput()->fromCache);
            const auto drawMs = drawWhole(*job.getOutput()->getPeaks(), image);
            logMessage("Warm (cached): hashed and loaded in " + juce::String(loadMs, 1) + " ms; drawn in " +
                       juce::String(drawMs, 2) + " ms");
            expect(loadMs + drawMs < 1000.0);
        }

        // Zooming: a 1600 px paint at a range of zooms on the cached peaks.
        {
            PeakBuildJob job(formats, &cache, file);
            core::JobContext context;
            expect(job.run(context).wasOk());
            const auto peaks = job.getOutput()->getPeaks();
            std::vector<io::PeakData::Column> columns(1600);
            double worst = 0.0;
            for (double span = 3600.0; span > 0.5; span /= 2.0)
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                for (int ch = 0; ch < 2; ++ch)
                    peaks->getColumns(ch, 1800.0 - span / 2.0, span / 1600.0, columns.data(), 1600);
                worst = juce::jmax(worst, juce::Time::getMillisecondCounterHiRes() - start);
            }
            logMessage("Worst column computation for a 1600 px view, from 1 hour down to 1 s: " +
                       juce::String(worst, 3) + " ms");
        }

        expect(file.deleteFile());
    }
};

static PeakBuildBench peakBuildBench;

} // namespace gedit::engine
