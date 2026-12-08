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

#include <array>
#include <cmath>
#include <vector>

namespace gedit::engine
{

namespace
{
/** A master with volume `volumeDb` and no devices. */
model::MasterMix masterAt(float volumeDb)
{
    model::MasterMix master;
    master.volumeDb = volumeDb;
    return master;
}
} // namespace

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

    /** The ids of the two test sources (fixed for the whole run). */
    static const juce::Uuid& sourceId(int index)
    {
        static const std::array<juce::Uuid, 2> ids{juce::Uuid(), juce::Uuid()};
        return ids[static_cast<size_t>(index)];
    }

    static std::vector<model::Source> sourcesModel()
    {
        return {model::Source{sourceId(0), juce::File(), 20.0, 120.0, 0.0},
                model::Source{sourceId(1), juce::File(), 20.0, 120.0, 0.0}};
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

    static model::Track track(std::vector<model::Clip> clips, float volumeDb = 0.0f, float pan = 0.0f,
                              bool muted = false, bool soloed = false)
    {
        model::Track t;
        t.clips = std::move(clips);
        t.mix.volumeDb = volumeDb;
        t.mix.pan = pan;
        t.mix.muted = muted;
        t.mix.soloed = soloed;
        return t;
    }

    /** One track holding `clips`. */
    static std::shared_ptr<const ArrangementSnapshot> snap(std::vector<model::Clip> clips, model::LoopRegion loop = {})
    {
        return snapTracks({track(std::move(clips))}, loop);
    }

    static std::shared_ptr<const ArrangementSnapshot> snapTracks(const std::vector<model::Track>& tracks,
                                                                 model::LoopRegion loop = {})
    {
        return ArrangementSnapshot::create(sourcesModel(), tracks, model::BeatGrid(120.0), loop);
    }

    struct Result
    {
        juce::AudioBuffer<float> buffer;
        double endBeats = 0.0;
    };

    /** Renders in one call with a fresh scratch big enough for the whole block. */
    static Result render(const ArrangementSnapshot& s, const SourceAudio& src, double fromBeats, int numSamples,
                         bool metronome = false)
    {
        const std::vector<const SourceAudio*> sources{&src};
        RenderScratch scratch;
        scratch.prepare(numSamples, static_cast<int>(s.tracks.size()));
        return render(s, sources, scratch, fromBeats, numSamples, metronome);
    }

    static Result render(const ArrangementSnapshot& s, SourceAudioList sources, RenderScratch& scratch,
                         double fromBeats, int numSamples, bool metronome = false)
    {
        Result r;
        r.buffer.setSize(2, numSamples);
        r.buffer.clear();
        r.endBeats =
            ArrangementRenderer::render(s, sources, scratch, r.buffer, 0, numSamples, fromBeats, {sr, metronome});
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

        runMixTests(src);
        runFadeTests();
    }

    /** A 20 s source holding a constant level per channel, so the output is the gain applied to it. */
    static SourceAudio makeConstantSource(float left, float right)
    {
        SourceAudio s;
        s.sampleRate = sr;
        s.buffer.setSize(2, static_cast<int>(20.0 * sr));
        juce::FloatVectorOperations::fill(s.buffer.getWritePointer(0), left, s.buffer.getNumSamples());
        juce::FloatVectorOperations::fill(s.buffer.getWritePointer(1), right, s.buffer.getNumSamples());
        return s;
    }

    static model::Clip withFades(model::Clip c, double inSeconds, double outSeconds,
                                 model::FadeCurve curve = model::FadeCurve::linear)
    {
        c.fadeIn = {inSeconds, curve};
        c.fadeOut = {outSeconds, curve};
        return c;
    }

    void runFadeTests()
    {
        // Source 0 is heard only on the left, source 1 only on the right: across a crossfade the left
        // channel is the outgoing clip's gain and the right channel the incoming clip's.
        const auto left = makeConstantSource(1.0f, 0.0f);
        const auto right = makeConstantSource(0.0f, 1.0f);
        const std::vector<const SourceAudio*> sides{&left, &right};
        const auto ones = makeConstantSource(1.0f, 1.0f);
        const std::vector<const SourceAudio*> onesOnly{&ones};

        const auto renderSeconds = [&](const ArrangementSnapshot& s, SourceAudioList sources, double seconds)
        {
            const auto n = static_cast<int>(seconds * sr);
            RenderScratch scratch;
            scratch.prepare(n, static_cast<int>(s.tracks.size()));
            return render(s, sources, scratch, 0.0, n).buffer;
        };
        const auto sampleAt = [](double seconds) { return static_cast<int>(std::lround(seconds * sr)); };

        beginTest("Clip fades: linear fade-in and equal-power fade-out shapes");
        {
            // 4 s clip at bar 1: 1 s linear fade-in, 1 s equal-power fade-out.
            auto c = clip(2.0, 6.0, 0.0);
            c.fadeIn = {1.0, model::FadeCurve::linear};
            c.fadeOut = {1.0, model::FadeCurve::equalPower};
            const auto out = renderSeconds(*snap({c}), onesOnly, 4.0);

            expectWithinAbsoluteError(out.getSample(0, 0), 0.0f, 1.0e-7f);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(0.25)), 0.25f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(1, sampleAt(0.5)), 0.5f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(2.0)), 1.0f, 1.0e-6f);
            // Half-way through the fade-out (0.5 s before the end): sin(pi/4).
            expectWithinAbsoluteError(out.getSample(0, sampleAt(3.5)), 0.70710678f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(3.0) - 1), 1.0f, 1.0e-6f);
            expect(out.getSample(0, sampleAt(4.0) - 1) < 1.0e-3f);
        }

        beginTest("Fades shorter than the anti-click fade use it; hard cuts keep it");
        {
            const auto s = snap({withFades(clip(2.0, 6.0, 0.0), 0.001, 0.0)});
            const auto& r = s->tracks[0].regions[0];
            expectWithinAbsoluteError(r.fadeInSeconds, ArrangementRenderer::fadeSeconds, 1.0e-12);
            expect(r.fadeInShape == dsp::FadeShape::linear);
            expectWithinAbsoluteError(r.fadeOutSeconds, ArrangementRenderer::fadeSeconds, 1.0e-12);
        }

        beginTest("Linear crossfade at a boundary: both sides play on and sum to unity");
        {
            // A (left) ends at 2 s; B (right) starts there. A's 0.5 s fade-out and B's 0.5 s fade-in
            // make one crossfade from 1.5 s to 2.5 s.
            const auto a = withFades(clip(2.0, 4.0, 0.0, 0.0f, 0), 0.0, 0.5);
            const auto b = withFades(clip(6.0, 8.0, 4.0, 0.0f, 1), 0.5, 0.0);
            const auto s = snapTracks({track({a, b})});
            const auto& regions = s->tracks[0].regions;
            expectWithinAbsoluteError(regions[0].getEndSeconds(), 2.5, 1.0e-9);      // A plays on under B's fade
            expectWithinAbsoluteError(regions[1].timelineStartSeconds, 1.5, 1.0e-9); // B starts early
            expectWithinAbsoluteError(regions[1].sourceStartSeconds, 5.5, 1.0e-9);

            const auto out = renderSeconds(*s, sides, 3.0);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(1.4)), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(out.getSample(1, sampleAt(1.4)), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(1.75)), 0.75f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(1, sampleAt(1.75)), 0.25f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(2.0)), 0.5f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(1, sampleAt(2.25)), 0.75f, 1.0e-5f);
            expectWithinAbsoluteError(out.getSample(1, sampleAt(2.6)), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(out.getSample(0, sampleAt(2.6)), 0.0f, 1.0e-6f);

            float worst = 0.0f;
            for (int i = sampleAt(1.5); i < sampleAt(2.5); ++i)
                worst = juce::jmax(worst, std::abs(out.getSample(0, i) + out.getSample(1, i) - 1.0f));
            expect(worst < 1.0e-5f, "linear crossfade sums to 1, worst error " + juce::String(worst));
        }

        beginTest("Equal-power crossfade keeps constant power; one-sided crossfades work too");
        {
            const auto a = withFades(clip(2.0, 4.0, 0.0, 0.0f, 0), 0.0, 0.25, model::FadeCurve::equalPower);
            const auto b = withFades(clip(6.0, 8.0, 4.0, 0.0f, 1), 0.25, 0.0, model::FadeCurve::equalPower);
            const auto out = renderSeconds(*snapTracks({track({a, b})}), sides, 3.0);
            float worst = 0.0f;
            for (int i = sampleAt(1.75); i < sampleAt(2.25); ++i)
            {
                const auto l = out.getSample(0, i), r = out.getSample(1, i);
                worst = juce::jmax(worst, std::abs(l * l + r * r - 1.0f));
            }
            expect(worst < 1.0e-5f, "equal-power crossfade keeps power, worst error " + juce::String(worst));
            expectWithinAbsoluteError(out.getSample(0, sampleAt(2.0)), 0.70710678f, 1.0e-5f);

            // Only the incoming clip has a fade: the crossfade lies after the boundary.
            const auto lateOnly = renderSeconds(
                *snapTracks({track({clip(2.0, 4.0, 0.0, 0.0f, 0), withFades(clip(6.0, 8.0, 4.0, 0.0f, 1), 0.5, 0.0)})}),
                sides, 3.0);
            expectWithinAbsoluteError(lateOnly.getSample(0, sampleAt(1.9)), 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(lateOnly.getSample(1, sampleAt(1.9)), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(lateOnly.getSample(0, sampleAt(2.25)), 0.5f, 1.0e-5f);
            expectWithinAbsoluteError(lateOnly.getSample(1, sampleAt(2.25)), 0.5f, 1.0e-5f);
        }

        beginTest("Crossfades only reach as far as the sources have audio");
        {
            // A plays to the end of its source (no audio after it), B's source starts 0.2 s before
            // the part it plays. A's fade-out is 0.5 s and B's fade-in 0.5 s.
            const auto a = withFades(clip(18.0, 20.0, 0.0, 0.0f, 0), 0.0, 0.5);
            const auto b = withFades(clip(0.2, 2.2, 4.0, 0.0f, 1), 0.5, 0.0);
            const auto s = snapTracks({track({a, b})});
            const auto& regions = s->tracks[0].regions;
            expectWithinAbsoluteError(regions[0].getEndSeconds(), 2.0, 1.0e-9);      // A can't play on
            expectWithinAbsoluteError(regions[0].fadeOutSeconds, 0.5, 1.0e-9);       // so it fades by 2 s
            expectWithinAbsoluteError(regions[1].timelineStartSeconds, 1.8, 1.0e-9); // B starts 0.2 s early
            expectWithinAbsoluteError(regions[1].fadeInSeconds, 0.7, 1.0e-9);        // and fades to 2.5 s
            expectWithinAbsoluteError(regions[1].sourceStartSeconds, 0.0, 1.0e-9);

            // No sudden steps around the boundary: each side ramps smoothly.
            const auto out = renderSeconds(*s, sides, 3.0);
            float biggestStep = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = sampleAt(1.0); i < out.getNumSamples(); ++i)
                    biggestStep = juce::jmax(biggestStep, std::abs(out.getSample(ch, i) - out.getSample(ch, i - 1)));
            expect(biggestStep < 1.0e-3f, "largest step " + juce::String(biggestStep));
        }

        beginTest("A seamless split with fades crossfades the same audio without a dip");
        {
            // The same source either side of the cut: a linear crossfade of identical audio is the audio.
            const auto s = snapTracks(
                {track({withFades(clip(0.0, 2.0, 0.0), 0.0, 0.25), withFades(clip(2.0, 4.0, 4.0), 0.25, 0.0)})});
            const auto out = renderSeconds(*s, onesOnly, 3.0);
            for (const auto t : {1.6, 1.8, 2.0, 2.2})
                expectWithinAbsoluteError(out.getSample(0, sampleAt(t)), 1.0f, 1.0e-5f);
        }
    }

    /** Second test source: twice the first one's ramp, so the two can be told apart and summed. */
    static SourceAudio makeSecondSource()
    {
        auto s = makeSource();
        s.buffer.applyGain(2.0f);
        return s;
    }

    static float maxDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float m = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < juce::jmin(a.getNumSamples(), b.getNumSamples()); ++i)
                m = juce::jmax(m, std::abs(a.getSample(ch, i) - b.getSample(ch, i)));
        return m;
    }

    void runMixTests(const SourceAudio& first)
    {
        const auto second = makeSecondSource();
        const std::vector<const SourceAudio*> both{&first, &second};

        // Renders tracks from beat 4 with a fresh scratch. Source sample at beat 4 + i is 96000 + i.
        const auto renderTracks = [&](const std::vector<model::Track>& tracks, int numSamples = 200)
        {
            const auto s = snapTracks(tracks);
            RenderScratch scratch;
            scratch.prepare(numSamples, static_cast<int>(tracks.size()));
            return render(*s, both, scratch, 4.0, numSamples);
        };
        const auto at = [](int i) { return ramp(4.0 * samplesPerBeat + i); };

        beginTest("A clip from a second source plays that source's audio");
        {
            const auto r = renderTracks({track({clip(0.0, 10.0, 0.0, 0.0f, 1)})});
            for (int i : {0, 100, 199})
                expectSample(r.buffer, i, 2.0f * at(i));
        }

        beginTest("Two tracks sum");
        {
            const auto r =
                renderTracks({track({clip(0.0, 10.0, 0.0, 0.0f, 0)}), track({clip(0.0, 10.0, 0.0, 0.0f, 1)})});
            for (int i : {0, 100, 199})
                expectSample(r.buffer, i, 3.0f * at(i));
        }

        beginTest("Mute and solo");
        {
            const auto a = [](bool muted, bool soloed)
            { return track({clip(0.0, 10.0, 0.0, 0.0f, 0)}, 0.0f, 0.0f, muted, soloed); };
            const auto b = [](bool muted, bool soloed)
            { return track({clip(0.0, 10.0, 0.0, 0.0f, 1)}, 0.0f, 0.0f, muted, soloed); };

            expectSample(renderTracks({a(true, false), b(false, false)}).buffer, 50, 2.0f * at(50)); // A muted
            expectSample(renderTracks({a(false, true), b(false, false)}).buffer, 50, at(50));        // A soloed
            expectSample(renderTracks({a(false, true), b(false, true)}).buffer, 50, 3.0f * at(50));  // both soloed
            expectSample(renderTracks({a(true, true), b(false, false)}).buffer, 50, 0.0f);           // mute beats solo
            expectEquals(renderTracks({a(true, false), b(true, false)}).buffer.getMagnitude(0, 200), 0.0f);

            const auto s = snapTracks({a(false, true), b(false, false)});
            expect(s->tracks[0].audible && !s->tracks[1].audible);
        }

        beginTest("Pan law and volume");
        {
            const auto centre = ArrangementRenderer::panGains(0.0f);
            expectEquals(centre.first, 1.0f);
            expectEquals(centre.second, 1.0f);
            const auto right = ArrangementRenderer::panGains(1.0f);
            expectEquals(right.first, 0.0f);
            expectEquals(right.second, 1.0f);
            const auto left = ArrangementRenderer::panGains(-1.0f);
            expectEquals(left.first, 1.0f);
            expectEquals(left.second, 0.0f);
            const auto halfRight = ArrangementRenderer::panGains(0.5f);
            const auto halfPanGain = std::sqrt(2.0f) * std::cos(0.375f * juce::MathConstants<float>::pi); // -5.3 dB
            expectWithinAbsoluteError(halfRight.first, halfPanGain, 1.0e-6f);
            expectEquals(halfRight.second, 1.0f);
            const auto beyond = ArrangementRenderer::panGains(-3.0f); // clamped
            expectEquals(beyond.second, 0.0f);

            expectEquals(ArrangementRenderer::volumeGain(0.0f), 1.0f);
            expectWithinAbsoluteError(ArrangementRenderer::volumeGain(-6.0f), juce::Decibels::decibelsToGain(-6.0f),
                                      1.0e-7f);
            expectWithinAbsoluteError(ArrangementRenderer::volumeGain(6.0f), juce::Decibels::decibelsToGain(6.0f),
                                      1.0e-6f);
            expectEquals(ArrangementRenderer::volumeGain(model::TrackMix::minVolumeDb), 0.0f);
            expectEquals(ArrangementRenderer::volumeGain(-100.0f), 0.0f);

            // -6 dB, panned half left: left at -6 dB, right a further 5.3 dB down. Clip gain stacks on top.
            const auto g = juce::Decibels::decibelsToGain(-6.0f);
            const auto clipGain = juce::Decibels::decibelsToGain(-2.0f);
            const auto r = renderTracks({track({clip(0.0, 10.0, 0.0, -2.0f, 0)}, -6.0f, -0.5f)});
            for (int i : {0, 100, 199})
            {
                expectWithinAbsoluteError(r.buffer.getSample(0, i), clipGain * g * at(i), 1.0e-6f);
                expectWithinAbsoluteError(r.buffer.getSample(1, i), -clipGain * g * halfPanGain * at(i), 1.0e-6f);
            }

            // A track at the minimum volume is silent.
            const auto silent = renderTracks({track({clip(0.0, 10.0, 0.0)}, model::TrackMix::minVolumeDb)});
            expectEquals(silent.buffer.getMagnitude(0, 200), 0.0f);
        }

        beginTest("Mixer changes ramp across a block instead of stepping");
        {
            const int n = 1000;
            RenderScratch scratch;
            scratch.prepare(n, 1);
            const auto loud = snapTracks({track({clip(0.0, 10.0, 0.0)})});
            const auto muted = snapTracks({track({clip(0.0, 10.0, 0.0)}, 0.0f, 0.0f, true)});
            const auto quiet = snapTracks({track({clip(0.0, 10.0, 0.0)}, -12.0f)});

            auto r = render(*loud, both, scratch, 4.0, n);
            expectSample(r.buffer, n - 1, at(n - 1));

            // Muting fades out over the next block...
            const auto from = 4.0 + n / samplesPerBeat;
            const auto src = [&](int i) { return ramp(4.0 * samplesPerBeat + n + i); };
            r = render(*muted, both, scratch, from, n);
            expectWithinAbsoluteError(r.buffer.getSample(0, 0), src(0), 0.01f * src(0));
            expectWithinAbsoluteError(r.buffer.getSample(0, n / 2), 0.5f * src(n / 2), 0.01f * src(n / 2));
            expect(std::abs(r.buffer.getSample(0, n - 1)) < 0.002f * src(n - 1));
            // ...and the block after is silent, with a zero meter.
            r = render(*muted, both, scratch, from + n / samplesPerBeat, n);
            expectEquals(r.buffer.getMagnitude(0, n), 0.0f);
            expectEquals(scratch.tracks[0].peak[0], 0.0f);

            // Unmuting to -12 dB fades in from silence.
            const auto g = juce::Decibels::decibelsToGain(-12.0f);
            r = render(*quiet, both, scratch, from, n);
            expect(std::abs(r.buffer.getSample(0, 0)) < 0.002f * src(0));
            expectWithinAbsoluteError(r.buffer.getSample(0, n - 1), g * src(n - 1), 0.01f * g * src(n - 1));
            r = render(*quiet, both, scratch, from, n);
            expectWithinAbsoluteError(r.buffer.getSample(0, 0), g * src(0), 1.0e-6f);
        }

        beginTest("Master volume scales the mix but not the track meters or the metronome");
        {
            const int n = 200;
            const auto tracks = std::vector<model::Track>{track({clip(0.0, 10.0, 0.0, 0.0f, 0)}, -6.0f),
                                                          track({clip(0.0, 10.0, 0.0, 0.0f, 1)})};
            const auto master = [&](float db)
            { return ArrangementSnapshot::create(sourcesModel(), tracks, model::BeatGrid(120.0), {}, masterAt(db)); };

            const auto unity = snapTracks(tracks);
            expectEquals(unity->masterGain, 1.0f);

            // The engine and export take the edit's master volume through fromEdit.
            model::Edit edit;
            edit.setMasterVolume(-6.0f);
            expectWithinAbsoluteError(ArrangementSnapshot::fromEdit(edit)->masterGain,
                                      juce::Decibels::decibelsToGain(-6.0f), 1.0e-7f);

            const auto down = master(-12.0f);
            const auto m = juce::Decibels::decibelsToGain(-12.0f);
            const auto g = juce::Decibels::decibelsToGain(-6.0f);
            expectWithinAbsoluteError(down->masterGain, m, 1.0e-7f);

            RenderScratch scratch;
            scratch.prepare(n, 2);
            const auto r = render(*down, both, scratch, 4.0, n);
            for (int i : {0, 100, 199})
                expectSample(r.buffer, i, m * (g + 2.0f) * at(i));
            // Track meters are pre-master.
            expectWithinAbsoluteError(scratch.tracks[0].peak[0], g * at(n - 1), 1.0e-6f);
            expectWithinAbsoluteError(scratch.tracks[1].peak[0], 2.0f * at(n - 1), 1.0e-6f);

            // At the minimum the output is silent, but the tracks are still metered.
            const auto off = master(model::TrackMix::minVolumeDb);
            expectEquals(off->masterGain, 0.0f);
            RenderScratch offScratch;
            offScratch.prepare(n, 2);
            const auto silent = render(*off, both, offScratch, 4.0, n);
            expectEquals(silent.buffer.getMagnitude(0, n), 0.0f);
            expect(offScratch.tracks[1].peak[0] > 0.0f);

            // The metronome isn't affected.
            const auto click = master(model::TrackMix::minVolumeDb);
            RenderScratch clickScratch;
            clickScratch.prepare(n, 2);
            const auto clicks = render(*click, both, clickScratch, 0.0, n, true);
            expect(clicks.buffer.getMagnitude(0, n) > 0.0f);
        }

        beginTest("Master volume changes ramp across a block instead of stepping");
        {
            const int n = 1000;
            const auto tracks = std::vector<model::Track>{track({clip(0.0, 10.0, 0.0)})};
            const auto loud = snapTracks(tracks);
            const auto off = ArrangementSnapshot::create(sourcesModel(), tracks, model::BeatGrid(120.0), {},
                                                         masterAt(model::TrackMix::minVolumeDb));
            RenderScratch scratch;
            scratch.prepare(n, 1);

            auto r = render(*loud, both, scratch, 4.0, n);
            expectSample(r.buffer, n - 1, at(n - 1));

            const auto from = 4.0 + n / samplesPerBeat;
            const auto src = [&](int i) { return ramp(4.0 * samplesPerBeat + n + i); };
            r = render(*off, both, scratch, from, n);
            expectWithinAbsoluteError(r.buffer.getSample(0, 0), src(0), 0.01f * src(0));
            expectWithinAbsoluteError(r.buffer.getSample(0, n / 2), 0.5f * src(n / 2), 0.01f * src(n / 2));
            expect(std::abs(r.buffer.getSample(0, n - 1)) < 0.002f * src(n - 1));
            r = render(*off, both, scratch, from + n / samplesPerBeat, n);
            expectEquals(r.buffer.getMagnitude(0, n), 0.0f);

            // Back up: fades in from silence.
            r = render(*loud, both, scratch, from, n);
            expect(std::abs(r.buffer.getSample(0, 0)) < 0.002f * src(0));
            expectWithinAbsoluteError(r.buffer.getSample(0, n - 1), src(n - 1), 0.01f * src(n - 1));
        }

        beginTest("Each track's post-fader peak is measured");
        {
            const int n = 200;
            const auto s = snapTracks({track({clip(0.0, 10.0, 0.0, 0.0f, 0)}, -6.0f, 1.0f),
                                       track({clip(0.0, 10.0, 0.0, 0.0f, 1)}, 0.0f, 0.0f, true),
                                       track({clip(0.0, 10.0, 0.0, 0.0f, 1)})});
            RenderScratch scratch;
            scratch.prepare(n, 3);
            render(*s, both, scratch, 4.0, n);
            const auto g = juce::Decibels::decibelsToGain(-6.0f);
            expectEquals(scratch.tracks[0].peak[0], 0.0f); // hard right
            expectWithinAbsoluteError(scratch.tracks[0].peak[1], g * at(n - 1), 1.0e-6f);
            expectEquals(scratch.tracks[1].peak[0], 0.0f); // muted
            expectWithinAbsoluteError(scratch.tracks[2].peak[0], 2.0f * at(n - 1), 1.0e-6f);

            // Slots map snapshot tracks to states; -1 means no state (still heard, not measured).
            const std::array<int, 3> slots{2, -1, 0};
            RenderScratch mapped;
            mapped.prepare(n, 3);
            juce::AudioBuffer<float> out(2, n);
            out.clear();
            ArrangementRenderer::render(*s, both, mapped, out, 0, n, 4.0, {sr, false, slots});
            expectWithinAbsoluteError(mapped.tracks[2].peak[1], g * at(n - 1), 1.0e-6f);
            expectWithinAbsoluteError(mapped.tracks[0].peak[0], 2.0f * at(n - 1), 1.0e-6f);
            expectEquals(mapped.tracks[1].peak[0], 0.0f);
            expectWithinAbsoluteError(out.getSample(0, 10), 2.0f * at(10), 1.0e-6f);
        }

        beginTest("Seamless continuation is per track and per source");
        {
            // Track 0: an untouched split at beat 4. Track 1: continues track 0's first clip, but on
            // another track. Track 2: same times as track 0, but the second half plays another source.
            const auto s = snapTracks({track({clip(0.0, 2.0, 0.0), clip(2.0, 4.0, 4.0)}), track({clip(2.0, 4.0, 4.0)}),
                                       track({clip(0.0, 2.0, 0.0), clip(2.0, 4.0, 4.0, 0.0f, 1)})});
            const auto& t0 = s->tracks[0].regions;
            const auto on = [](double seconds) { return seconds > 0.0; };
            expect(on(t0[0].fadeInSeconds) && !on(t0[0].fadeOutSeconds) && !on(t0[1].fadeInSeconds) &&
                   on(t0[1].fadeOutSeconds));
            const auto& t1 = s->tracks[1].regions;
            expect(on(t1[0].fadeInSeconds) && on(t1[0].fadeOutSeconds));
            const auto& t2 = s->tracks[2].regions;
            expect(on(t2[0].fadeOutSeconds) && on(t2[1].fadeInSeconds));
            expectEquals(t2[1].sourceIndex, 1);

            // Track 0 plays straight through the split.
            const auto r = renderTracks({track({clip(0.0, 2.0, 0.0), clip(2.0, 4.0, 4.0)})});
            for (int i : {0, 1, 100})
                expectSample(r.buffer, i, at(i));
            // Track 1 fades in at beat 4.
            expectSample(renderTracks({track({clip(2.0, 4.0, 4.0)})}).buffer, 0, 0.0f);
        }

        beginTest("Clips of an unknown source are left out; missing audio is silent");
        {
            auto stray = clip(0.0, 10.0, 0.0);
            stray.sourceId = juce::Uuid();
            expect(snapTracks({track({stray})})->tracks[0].regions.empty());

            const auto s = snapTracks({track({clip(0.0, 10.0, 0.0, 0.0f, 1)})});
            const std::vector<const SourceAudio*> onlyFirst{&first};
            RenderScratch scratch;
            scratch.prepare(100, 1);
            expectEquals(render(*s, onlyFirst, scratch, 4.0, 100).buffer.getMagnitude(0, 100), 0.0f);
        }

        beginTest("A block longer than the scratch is rendered in chunks");
        {
            const auto s =
                snapTracks({track({clip(0.0, 10.0, 0.0)}), track({clip(1.0, 5.0, 2.0, 0.0f, 1)})}, {{4.0, 4.1}, true});
            RenderScratch big, small;
            big.prepare(5000, 2);
            small.prepare(300, 2);
            const auto a = render(*s, both, big, 3.95, 5000);
            const auto b = render(*s, both, small, 3.95, 5000);
            expectWithinAbsoluteError(a.endBeats, b.endBeats, 1.0e-9);
            expect(maxDifference(a.buffer, b.buffer) < 1.0e-6f);
        }
    }
};

static RendererTests rendererTests;

} // namespace gedit::engine
