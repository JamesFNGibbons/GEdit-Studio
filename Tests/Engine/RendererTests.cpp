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

#include "Engine/ArrangementRenderer.h"

namespace gedit::engine
{

class RendererTests : public juce::UnitTest
{
public:
    RendererTests() : juce::UnitTest("ArrangementRenderer", "GEdit") {}

    // 48 kHz, 120 BPM: one beat = 0.5 s = 24000 samples.
    static constexpr double sr = 48000.0;
    static constexpr double samplesPerBeat = 24000.0;
    static constexpr float step = 1.0e-6f;

    /** 20 s source: left = ramp (sample index * step), right = -ramp. Value identifies the source sample. */
    static SourceAudio makeSource()
    {
        SourceAudio s;
        s.sampleRate = sr;
        const int len = static_cast<int>(20.0 * sr);
        s.buffer.setSize(2, len);
        for (int i = 0; i < len; ++i)
        {
            s.buffer.setSample(0, i, static_cast<float>(i) * step);
            s.buffer.setSample(1, i, -static_cast<float>(i) * step);
        }
        return s;
    }

    static float ramp(double sourceSample) { return static_cast<float>(sourceSample) * step; }

    static model::Clip clip(double srcStart, double srcEnd, double startBeats, float gainDb = 0.0f)
    {
        model::Clip c;
        c.sourceStartSeconds = srcStart;
        c.sourceEndSeconds = srcEnd;
        c.timelineStartBeats = startBeats;
        c.gainDb = gainDb;
        return c;
    }

    static std::shared_ptr<const ArrangementSnapshot> snap(std::vector<model::Clip> clips, model::LoopRegion loop = {})
    {
        return ArrangementSnapshot::create(clips, model::BeatGrid(120.0), loop);
    }

    struct Result
    {
        juce::AudioBuffer<float> buffer;
        double endBeats = 0.0;
    };

    static Result render(const ArrangementSnapshot& s, const SourceAudio& src, double fromBeats, int numSamples,
                         bool metronome = false)
    {
        Result r;
        r.buffer.setSize(2, numSamples);
        r.buffer.clear();
        r.endBeats = ArrangementRenderer::render(s, &src, r.buffer, 0, numSamples, fromBeats, {sr, metronome});
        return r;
    }

    void expectSample(const juce::AudioBuffer<float>& b, int i, float expected, float tol = 1.0e-6f)
    {
        expectWithinAbsoluteError(b.getSample(0, i), expected, tol, "left @" + juce::String(i));
        expectWithinAbsoluteError(b.getSample(1, i), -expected, tol, "right @" + juce::String(i));
    }

    void runTest() override
    {
        const auto src = makeSource();
        const int fadeLen = static_cast<int>(ArrangementRenderer::fadeSeconds * sr); // 144

        beginTest("Clip plays its source region");
        {
            // Source 2..4 s placed at beat 8 (timeline 4 s). Render from timeline 4.5 s.
            const auto s = snap({clip(2.0, 4.0, 8.0)});
            const auto r = render(*s, src, 9.0, 1000);
            for (int i : {0, 1, 500, 999})
                expectSample(r.buffer, i, ramp(2.5 * sr + i));
            expectWithinAbsoluteError(r.endBeats, 9.0 + 1000.0 / samplesPerBeat, 1.0e-9);
        }

        beginTest("Gap renders silence");
        {
            const auto s = snap({clip(0.0, 1.0, 0.0), clip(5.0, 6.0, 4.0)}); // gap: beats 2..4
            const auto r = render(*s, src, 2.2, static_cast<int>(1.6 * samplesPerBeat));
            expectEquals(r.buffer.getMagnitude(0, r.buffer.getNumSamples()), 0.0f);
        }

        beginTest("Clip gain is applied");
        {
            const auto s = snap({clip(0.0, 10.0, 0.0, -6.0f)});
            const auto g = juce::Decibels::decibelsToGain(-6.0f);
            const auto r = render(*s, src, 4.0, 100);
            for (int i : {0, 50, 99})
                expectSample(r.buffer, i, g * ramp(4.0 * samplesPerBeat + i));
        }

        beginTest("Fades at clip start and end");
        {
            // Clip at beat 2 (sample 48000) playing source from 3 s, 1 s long.
            const auto s = snap({clip(3.0, 4.0, 2.0)});
            const auto start = 3.0 * sr;

            auto r = render(*s, src, 2.0, fadeLen * 2);
            expectSample(r.buffer, 0, 0.0f);
            expectSample(r.buffer, fadeLen / 2, 0.5f * ramp(start + fadeLen / 2), 1.0e-5f);
            expectSample(r.buffer, fadeLen + 10, ramp(start + fadeLen + 10));

            // End of clip: beat 4 = sample 96000. Render the last 2 fades' worth plus some gap.
            r = render(*s, src, 4.0 - 2.0 * fadeLen / samplesPerBeat, fadeLen * 3);
            expectSample(r.buffer, 0, ramp(start + sr - 2 * fadeLen));
            expectSample(r.buffer, fadeLen + fadeLen / 2, 0.5f * ramp(start + sr - fadeLen / 2), 1.0e-5f);
            expect(std::abs(r.buffer.getSample(0, 2 * fadeLen - 1)) < 0.01f * ramp(start + sr));
            expectEquals(r.buffer.getMagnitude(0, 2 * fadeLen, fadeLen), 0.0f);
        }

        beginTest("Seamless split has no fade");
        {
            const auto s = snap({clip(0.0, 2.0, 0.0), clip(2.0, 4.0, 4.0)}); // split at beat 4, untouched
            const auto r = render(*s, src, 4.0 - 100.0 / samplesPerBeat, 200);
            for (int i : {0, 99, 100, 101, 199})
                expectSample(r.buffer, i, ramp(4.0 * samplesPerBeat - 100 + i));
        }

        beginTest("Butt-joined cut fades both sides");
        {
            const auto s = snap({clip(0.0, 2.0, 0.0), clip(8.0, 10.0, 4.0)});
            const auto r = render(*s, src, 4.0 - 100.0 / samplesPerBeat, 200);
            expect(std::abs(r.buffer.getSample(0, 99)) < 0.02f * ramp(4.0 * samplesPerBeat));
            expectSample(r.buffer, 100, 0.0f);
        }

        beginTest("Loop wraps sample-accurately");
        {
            model::LoopRegion loop{{1.0, 2.0}, true}; // samples 24000..48000
            const auto s = snap({clip(0.0, 20.0, 0.0)}, loop);
            const auto from = 1.9; // sample 45600: 2400 samples before the loop end
            const auto r = render(*s, src, from, 9600);
            expectSample(r.buffer, 0, ramp(45600));
            expectSample(r.buffer, 2399, ramp(47999));
            expectSample(r.buffer, 2400, ramp(24000));
            expectSample(r.buffer, 9599, ramp(24000 + 7199));
            expectWithinAbsoluteError(r.endBeats, 1.0 + 7200.0 / samplesPerBeat, 1.0e-9);
        }

        beginTest("Tiny loop wraps many times in one block");
        {
            model::LoopRegion loop{{1.0, 1.01}, true}; // 240 samples
            const auto s = snap({clip(0.0, 20.0, 0.0)}, loop);
            const auto r = render(*s, src, 1.0, 1000);
            bool allMatch = true;
            for (int i = 0; i < 1000; ++i)
                allMatch = allMatch && std::abs(r.buffer.getSample(0, i) - ramp(24000 + i % 240)) < 1.0e-6f;
            expect(allMatch);
            expectWithinAbsoluteError(r.endBeats, 1.0 + (1000 % 240) / samplesPerBeat, 1.0e-9);
        }

        beginTest("Playhead past the loop plays on; disabled loop ignored");
        {
            model::LoopRegion loop{{1.0, 2.0}, true};
            auto s = snap({clip(0.0, 20.0, 0.0)}, loop);
            auto r = render(*s, src, 3.0, 100);
            expectWithinAbsoluteError(r.endBeats, 3.0 + 100.0 / samplesPerBeat, 1.0e-9);

            loop.enabled = false;
            s = snap({clip(0.0, 20.0, 0.0)}, loop);
            r = render(*s, src, 1.9, 4800);
            expectWithinAbsoluteError(r.endBeats, 2.1, 1.0e-9);
        }

        beginTest("Metronome clicks on beats");
        {
            const auto s = snap({});
            const auto r = render(*s, src, 0.0, static_cast<int>(samplesPerBeat * 2), true);
            expect(r.buffer.getMagnitude(0, 0, 1000) > 0.1f);
            expectEquals(r.buffer.getMagnitude(0, 3000, 20000), 0.0f);
            expect(r.buffer.getMagnitude(0, static_cast<int>(samplesPerBeat), 1000) > 0.1f);

            const auto silent = render(*s, src, 0.0, 1000, false);
            expectEquals(silent.buffer.getMagnitude(0, 0, 1000), 0.0f);
        }
    }
};

static RendererTests rendererTests;

} // namespace gedit::engine
