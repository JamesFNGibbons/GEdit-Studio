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

#include "Engine/Mastering/WaveformPeaks.h"
#include "UI/Master/WaveformScale.h"
#include "UI/Master/WaveformStream.h"

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace gedit::ui
{

/** The Master waveform's calibrated amplitude scale (fixed, +1 dBFS at the edge, never fitted to the
    audio) and the logic that keeps a stale render from painting while one streams in. */
class WaveformScaleTests : public juce::UnitTest
{
public:
    WaveformScaleTests() : juce::UnitTest("WaveformScale", "GEdit") {}

    using Mode = WaveformScale::Mode;

    /** A mipmap of a constant-ish signal whose loudest sample is `peak` and which holds a 0.5 too. */
    static engine::WaveformPeaks peaksWith(float peak)
    {
        std::vector<float> samples(4096, 0.1f);
        samples[100] = 0.5f;
        samples[3000] = peak;
        engine::WaveformPeaksBuilder builder;
        builder.prepare(48000.0, static_cast<juce::int64>(samples.size()));
        builder.process(samples.data(), samples.data(), static_cast<int>(samples.size()));
        return builder.finish();
    }

    static std::shared_ptr<const engine::MasterPreview> partialAt(juce::int64 rendered, bool complete = false)
    {
        auto p = std::make_shared<engine::MasterPreview>();
        p->totalSamples = 48000;
        p->renderedSamples = rendered;
        p->complete = complete;
        return p;
    }

    void runTest() override
    {
        // 200 px tall from y = 0: the centre at 100, the edges (+1 dBFS) 100 px either side.
        const juce::Rectangle<float> area(0.0f, 0.0f, 300.0f, 200.0f);
        const auto topGain = std::pow(10.0f, 1.0f / 20.0f);
        const auto halfHeight = 100.0f;

        beginTest("Linear: y = sample x (half-height / 10^(1/20)), from the centre");
        {
            expectWithinAbsoluteError(WaveformScale::getTopGain(), 1.1220185f, 1.0e-6f);
            // -6.02 dBFS (0.5) lands exactly where the formula puts it.
            const auto expected = 100.0f - 0.5f * halfHeight / topGain;
            expectWithinAbsoluteError(WaveformScale::yForSample(0.5f, area, Mode::linear), expected, 1.0e-4f);
            expectWithinAbsoluteError(expected, 55.4377f, 1.0e-3f);
            expectWithinAbsoluteError(WaveformScale::yForSample(-0.5f, area, Mode::linear), 200.0f - expected, 1.0e-4f);
            expectWithinAbsoluteError(WaveformScale::yForSample(0.0f, area, Mode::linear), 100.0f, 1.0e-6f);
        }

        beginTest("0 dBFS is the 0 dBFS line, not the edge; +1 dBFS is the edge; beyond is clipped");
        {
            const auto zeroDb = WaveformScale::yForSample(1.0f, area, Mode::linear);
            expectWithinAbsoluteError(zeroDb, 100.0f - halfHeight / topGain, 1.0e-4f);
            expectGreaterThan(zeroDb, 10.0f); // about 10.9 px below the edge
            expectWithinAbsoluteError(WaveformScale::yForSample(topGain, area, Mode::linear), 0.0f, 1.0e-4f);
            expectWithinAbsoluteError(WaveformScale::yForSample(4.0f, area, Mode::linear), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(WaveformScale::yForSample(-4.0f, area, Mode::linear), 200.0f, 1.0e-6f);
            expect(WaveformScale::isOver(1.01f) && WaveformScale::isOver(-1.01f));
            expect(!WaveformScale::isOver(1.0f) && !WaveformScale::isOver(0.99f));
        }

        beginTest("The scale is independent of the content");
        {
            // Two previews, one quiet and one hot: 0.5 is the same pixel in both, and in both the quiet
            // track's own peak is drawn at its true size, not stretched to fill the height.
            const auto quiet = peaksWith(0.25f);
            const auto hot = peaksWith(1.4f);
            expectWithinAbsoluteError(quiet.getPeak(), 0.5f, 0.0f);
            expectWithinAbsoluteError(hot.getPeak(), 1.4f, 0.0f);
            const auto yQuiet = WaveformScale::yForSample(quiet.getBucket(0, 1).max, area, Mode::linear);
            const auto yHot = WaveformScale::yForSample(hot.getBucket(0, 1).max, area, Mode::linear);
            expectWithinAbsoluteError(yQuiet, yHot, 0.0f);
            expectWithinAbsoluteError(yQuiet, 100.0f - 0.5f * halfHeight / topGain, 1.0e-4f);
            expectGreaterThan(WaveformScale::yForSample(quiet.getPeak(), area, Mode::linear), 50.0f); // small
        }

        beginTest("Decibels: a fixed range from +1 dBFS at the edge to -48 dBFS at the centre");
        {
            const auto range = WaveformScale::headroomDb - WaveformScale::floorDb; // 49 dB
            const auto yFor = [&](float db)
            { return WaveformScale::yForSample(WaveformScale::gainFor(db), area, Mode::decibels); };
            expectWithinAbsoluteError(yFor(1.0f), 0.0f, 1.0e-3f);
            expectWithinAbsoluteError(yFor(0.0f), 100.0f - halfHeight * 48.0f / range, 1.0e-3f);
            expectWithinAbsoluteError(yFor(-6.0f), 100.0f - halfHeight * 42.0f / range, 1.0e-3f);
            expectWithinAbsoluteError(yFor(-24.0f), 100.0f - halfHeight * 24.0f / range, 1.0e-3f);
            expectWithinAbsoluteError(yFor(-48.0f), 100.0f, 1.0e-3f);
            expectWithinAbsoluteError(yFor(-80.0f), 100.0f, 1.0e-6f); // below the floor: the centre
            expectWithinAbsoluteError(WaveformScale::yForSample(0.0f, area, Mode::decibels), 100.0f, 1.0e-6f);
            expectWithinAbsoluteError(WaveformScale::yForSample(-WaveformScale::gainFor(-6.0f), area, Mode::decibels),
                                      100.0f + halfHeight * 42.0f / range, 1.0e-3f);
        }

        beginTest("dbForY inverts yForSample in both modes");
        {
            for (const auto mode : {Mode::linear, Mode::decibels})
                for (const auto db : {0.0f, -1.0f, -3.0f, -6.0f, -12.0f, -24.0f})
                {
                    const auto y = WaveformScale::yForSample(WaveformScale::gainFor(db), area, mode);
                    expectWithinAbsoluteError(WaveformScale::dbForY(y, area, mode), db, 1.0e-3f);
                    const auto yBelow = WaveformScale::yForSample(-WaveformScale::gainFor(db), area, mode);
                    expectWithinAbsoluteError(WaveformScale::dbForY(yBelow, area, mode), db, 1.0e-3f);
                }
            expect(std::isinf(WaveformScale::dbForY(100.0f, area, Mode::linear)));
            expect(std::isinf(WaveformScale::dbForY(100.0f, area, Mode::decibels)));
            expectWithinAbsoluteError(WaveformScale::dbForY(0.0f, area, Mode::linear), 1.0f, 1.0e-4f);
            expectWithinAbsoluteError(WaveformScale::dbForY(-50.0f, area, Mode::linear), 1.0f, 1.0e-4f); // clipped
        }

        beginTest("A stale render's partials and completion are ignored");
        {
            PreviewStream stream;
            const auto first = stream.begin();
            expect(stream.offerPartial(first, partialAt(0)));
            expect(stream.offerPartial(first, partialAt(4800)));
            expect(!stream.offerPartial(first, partialAt(2400))); // never runs backwards
            expectEquals(stream.getPartial()->renderedSamples, static_cast<juce::int64>(4800));
            expect(!stream.offerPartial(first, partialAt(48000, true))); // a complete one isn't a partial
            expect(!stream.offerPartial(first, nullptr));

            const auto second = stream.begin(); // a parameter changed: a new render
            expect(!stream.isStreaming());      // the old one's partial is dropped at once
            expect(!stream.offerPartial(first, partialAt(9600)));
            expect(!stream.isStreaming());
            expect(!stream.finish(first)); // the old one finishing changes nothing
            expect(stream.offerPartial(second, partialAt(1200)));
            expect(!stream.finish(first));
            expect(stream.isStreaming());
            expect(stream.finish(second));
            expect(!stream.isStreaming());
            expect(stream.isCurrent(second) && !stream.isCurrent(first));
        }

        beginTest("New columns fade in over the fade time");
        {
            JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal")
            expect(PreviewStream::fadeInAlpha(0.0, 150.0) == 0.0f);
            expect(PreviewStream::fadeInAlpha(150.0, 150.0) == 1.0f);
            expect(PreviewStream::fadeInAlpha(1000.0, 150.0) == 1.0f);
            expect(PreviewStream::fadeInAlpha(10.0, 0.0) == 1.0f);
            JUCE_END_IGNORE_WARNINGS_GCC_LIKE
            expectWithinAbsoluteError(PreviewStream::fadeInAlpha(75.0, 150.0), 0.5f, 1.0e-6f);
        }
    }
};

static WaveformScaleTests waveformScaleTests;

} // namespace gedit::ui
