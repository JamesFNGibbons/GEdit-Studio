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

#include "../Detail/SyntheticArrangement.h"
#include "DSP/Framework/EffectRegistry.h"
#include "Engine/ArrangementRenderer.h"
#include "Engine/DeviceChain.h"
#include "Engine/MasterBus.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "Engine/OfflineRenderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace gedit::engine
{

namespace
{
/** A pure delay that reports its latency: lets the tests check latency compensation without depending
    on the mastering effects. Registered in the test runner only. */
class TestLatencyEffect final : public dsp::Effect
{
public:
    static constexpr int delaySamples = 100;

    static const dsp::EffectDescriptor& descriptor()
    {
        static const dsp::EffectDescriptor instance{"gedit.test.latency", "Test Latency", "Test", 1};
        return instance;
    }
    const dsp::EffectDescriptor& getDescriptor() const override { return descriptor(); }
    int getLatencySamples() const noexcept override { return delaySamples; }

    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override
    {
        auto& block = context.getOutputBlock();
        const auto channels = juce::jmin(static_cast<size_t>(2), block.getNumChannels());
        for (size_t ch = 0; ch < channels; ++ch)
        {
            auto& line = lines[ch];
            auto* data = block.getChannelPointer(ch);
            auto position = positions[ch];
            for (size_t i = 0; i < block.getNumSamples(); ++i)
            {
                const auto in = data[i];
                data[i] = line[position];
                line[position] = in;
                position = (position + 1) % line.size();
            }
            positions[ch] = position;
        }
    }

protected:
    void prepareEffect(const juce::dsp::ProcessSpec&) override
    {
        for (auto& line : lines)
            line.assign(static_cast<size_t>(delaySamples), 0.0f);
        positions = {0, 0};
    }
    void resetEffect() override
    {
        for (auto& line : lines)
            std::fill(line.begin(), line.end(), 0.0f);
        positions = {0, 0};
    }

private:
    std::array<std::vector<float>, 2> lines;
    std::array<size_t, 2> positions{0, 0};
};

GEDIT_REGISTER_EFFECT(TestLatencyEffect);
} // namespace

/** Devices on tracks and the master: real-time and offline renders match, latency is compensated in
    offline renders, the A/B switch bypasses the master chain and settings update running effects. */
class DeviceChainTests : public juce::UnitTest
{
public:
    DeviceChainTests() : juce::UnitTest("Device chains (engine)", "GEdit") {}

    static constexpr double rate = 48000.0;
    static constexpr int block = 512;

    static model::EffectSlot gainSlot(float db)
    {
        auto slot = mastering::makeSlot(mastering::gainId,
                                        [db](dsp::Effect& e) { mastering::set(e, mastering::Role::gain, db); });
        jassert(slot.has_value());
        return slot.value_or(model::EffectSlot{});
    }

    static model::EffectSlot latencySlot()
    {
        auto slot = mastering::makeSlot("gedit.test.latency", {});
        jassert(slot.has_value());
        return slot.value_or(model::EffectSlot{});
    }

    /** Two tracks of 8 s of music, the first with `trackDevices`, and `master` on the master. */
    struct Arrangement
    {
        std::vector<std::unique_ptr<SourceAudio>> audio;
        std::vector<const SourceAudio*> sources;
        std::shared_ptr<const ArrangementSnapshot> snapshot;
    };

    static Arrangement makeArrangement(const model::EffectChainState& trackDevices, const model::MasterMix& master)
    {
        Arrangement a;
        std::vector<model::Source> sources;
        std::vector<model::Track> tracks;
        for (int t = 0; t < 2; ++t)
        {
            auto audio = std::make_unique<SourceAudio>();
            audio->buffer = test::makeMusic(8.0, rate, static_cast<std::uint32_t>(t + 3));
            audio->sampleRate = rate;
            a.sources.push_back(audio.get());
            a.audio.push_back(std::move(audio));
            sources.push_back(model::Source{juce::Uuid(), juce::File(), 8.0, 120.0, 0.0, 0.0});

            model::Track track;
            track.mix.volumeDb = -2.0f;
            track.mix.pan = t == 0 ? -0.3f : 0.4f;
            model::Clip clip;
            clip.sourceId = sources.back().id;
            clip.sourceStartSeconds = 0.0;
            clip.sourceEndSeconds = 8.0;
            clip.timelineStartBeats = 0.0;
            track.clips.push_back(clip);
            if (t == 0)
                track.devices = trackDevices;
            tracks.push_back(track);
        }
        a.snapshot = ArrangementSnapshot::create(sources, tracks, model::BeatGrid(120.0), {}, master);
        return a;
    }

    static juce::AudioBuffer<float> renderOffline(const Arrangement& a)
    {
        OfflineRenderer::Settings settings;
        settings.range = {0.0, 16.0};
        settings.sampleRate = rate;
        settings.blockSize = block;
        juce::AudioBuffer<float> out;
        const auto result = OfflineRenderer::render(*a.snapshot, a.sources, settings, out);
        jassert(result.wasOk());
        juce::ignoreUnused(result);
        return out;
    }

    /** The audio callback's path: the renderer in device-sized blocks, with the engine's DeviceChains
        and its MasterBus (meters and A/B). */
    static juce::AudioBuffer<float> renderRealtime(const Arrangement& a, int length)
    {
        RenderScratch scratch;
        scratch.prepare(block, 256);
        MasterBus bus;
        bus.prepare(rate, block);

        std::vector<std::unique_ptr<DeviceChain>> owners;
        std::vector<DeviceChain*> chains;
        for (const auto& track : a.snapshot->tracks)
        {
            if (track.devices.isEmpty())
            {
                chains.push_back(nullptr);
                continue;
            }
            owners.push_back(std::make_unique<DeviceChain>(track.devices, rate, block));
            chains.push_back(owners.back().get());
        }
        std::unique_ptr<DeviceChain> master;
        if (!a.snapshot->masterDevices.isEmpty())
            master = std::make_unique<DeviceChain>(a.snapshot->masterDevices, rate, block);
        bus.setChain(master.get(), a.snapshot->masterChainBypassed);

        ArrangementRenderer::Options options{rate, false};
        options.trackChains = chains;
        options.master = &bus;

        juce::AudioBuffer<float> out(2, length);
        out.clear();
        juce::AudioBuffer<float> device(2, block);
        double position = 0.0;
        for (int done = 0; done < length;)
        {
            const auto n = juce::jmin(block, length - done);
            device.clear();
            position = ArrangementRenderer::render(*a.snapshot, a.sources, scratch, device, 0, n, position, options);
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom(ch, done, device, ch, 0, n);
            done += n;
        }
        return out;
    }

    float maxDifference(const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y)
    {
        expectEquals(x.getNumSamples(), y.getNumSamples());
        float worst = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < juce::jmin(x.getNumSamples(), y.getNumSamples()); ++i)
                worst = juce::jmax(worst, std::abs(x.getSample(ch, i) - y.getSample(ch, i)));
        return worst;
    }

    void runTest() override
    {
        model::EffectChainState trackChain;
        trackChain.slots.push_back(gainSlot(-6.0f));
        model::MasterMix master;
        master.devices.slots.push_back(gainSlot(3.0f));

        beginTest("Track and master devices change the render");
        {
            const auto plain = renderOffline(makeArrangement({}, {}));
            const auto processed = renderOffline(makeArrangement(trackChain, master));
            expect(maxDifference(plain, processed) > 0.01f);
        }

        beginTest("Offline renders match the real-time path sample for sample");
        {
            const auto a = makeArrangement(trackChain, master);
            const auto offline = renderOffline(a);
            const auto realtime = renderRealtime(a, offline.getNumSamples());
            expectLessThan(maxDifference(offline, realtime), 1.0e-6f);
        }

        beginTest("Master latency is compensated exactly in offline renders");
        {
            model::MasterMix latent;
            latent.devices.slots.push_back(latencySlot());
            const auto plain = renderOffline(makeArrangement({}, {}));
            const auto delayed = renderOffline(makeArrangement({}, latent));
            expectEquals(delayed.getNumSamples(), plain.getNumSamples());
            expectLessThan(maxDifference(plain, delayed), 1.0e-6f);
        }

        beginTest("The A/B switch bypasses the master devices in renders");
        {
            auto bypassed = master;
            bypassed.chainBypassed = true;
            const auto plain = renderOffline(makeArrangement({}, {}));
            const auto original = renderOffline(makeArrangement({}, bypassed));
            expectLessThan(maxDifference(plain, original), 1.0e-6f);
        }

        beginTest("Settings update the running effects; structure changes need a new chain");
        {
            model::EffectChainState chainState;
            chainState.slots.push_back(gainSlot(0.0f));
            DeviceChain chain(chainState, rate, block);
            expect(!chain.isEmpty());

            auto louder = chainState;
            louder.slots.front().state = gainSlot(-12.0f).state;
            expect(chain.canUpdateTo(louder));
            chain.update(louder);

            juce::AudioBuffer<float> buffer(2, 48000);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                    buffer.setSample(ch, i, 0.5f);
            chain.process(buffer, 0, buffer.getNumSamples());
            // After the parameter ramp the gain is -12 dB.
            expectWithinAbsoluteError(buffer.getSample(0, buffer.getNumSamples() - 1),
                                      0.5f * juce::Decibels::decibelsToGain(-12.0f), 1.0e-4f);

            auto longer = chainState;
            longer.slots.push_back(gainSlot(0.0f));
            expect(!chain.canUpdateTo(longer));
        }

        beginTest("Devices of unknown types pass audio through");
        {
            model::EffectChainState unknown;
            model::EffectSlot slot;
            slot.typeId = "gedit.not.a.real.effect";
            unknown.slots.push_back(slot);
            DeviceChain chain(unknown, rate, block);
            expect(chain.isEmpty());
            expect(chain.canUpdateTo(unknown));
        }

        beginTest("Level matching follows the integrated loudness difference");
        {
            dsp::LoudnessMeter::Reading mastered{}, original{};
            mastered.integratedLufs = -9.0f;
            original.integratedLufs = -15.5f;
            mastered.shortTermLufs = -8.0f;
            original.shortTermLufs = -14.0f;
            expectWithinAbsoluteError(MasterBus::computeLevelMatchDb(mastered, original), 6.5f, 1.0e-5f);

            original.integratedLufs = -std::numeric_limits<float>::infinity(); // not enough audio yet
            expectWithinAbsoluteError(MasterBus::computeLevelMatchDb(mastered, original), 6.0f, 1.0e-5f);

            original.shortTermLufs = -100.0f; // silence
            expectWithinAbsoluteError(MasterBus::computeLevelMatchDb(mastered, original), 0.0f, 1.0e-5f);

            original.integratedLufs = -60.0f;
            mastered.integratedLufs = 0.0f;
            expectWithinAbsoluteError(MasterBus::computeLevelMatchDb(mastered, original), 24.0f, 1.0e-5f);
        }
    }
};

static DeviceChainTests deviceChainTests;

} // namespace gedit::engine
