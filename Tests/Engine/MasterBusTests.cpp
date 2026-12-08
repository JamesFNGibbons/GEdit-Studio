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
#include "Engine/DeviceChain.h"
#include "Engine/MasterBus.h"
#include "Engine/Mastering/MasteringDevices.h"

#include <cmath>

namespace gedit::engine
{

/** The master bus's loudness meters: the mastered reading is taken after the chain, the A/B switch
    only changes what is heard (both meters keep measuring), and automatic resets (play from stop, a
    changed chain) restart the integrated measurement, rate-limited. */
class MasterBusTests : public juce::UnitTest
{
public:
    MasterBusTests() : juce::UnitTest("Master bus meters", "GEdit") {}

    static constexpr double rate = 48000.0;
    static constexpr int block = 512;

    static model::EffectChainState gainChain(float db)
    {
        model::EffectChainState chain;
        auto slot = mastering::makeSlot(mastering::gainId,
                                        [db](dsp::Effect& e) { mastering::set(e, mastering::Role::gain, db); });
        jassert(slot.has_value());
        if (slot.has_value())
            chain.slots.push_back(*slot);
        return chain;
    }

    /** Plays `input` (scaled by `gain`) through `bus` in device-sized blocks; what the bus outputs goes
        to `output` if given. */
    static void play(MasterBus& bus, const juce::AudioBuffer<float>& input, float gain = 1.0f,
                     juce::AudioBuffer<float>* output = nullptr)
    {
        juce::AudioBuffer<float> device(2, block);
        for (int done = 0; done < input.getNumSamples();)
        {
            const auto n = juce::jmin(block, input.getNumSamples() - done);
            for (int ch = 0; ch < 2; ++ch)
                device.copyFrom(ch, 0, input.getReadPointer(ch, done), n, gain);
            bus.processMaster(device, n);
            if (output != nullptr)
                for (int ch = 0; ch < 2; ++ch)
                    output->copyFrom(ch, done, device, ch, 0, n);
            done += n;
        }
    }

    void runTest() override
    {
        const auto music = test::makeMusic(10.0, rate, 5);

        beginTest("The mastered meter reads after the chain");
        {
            DeviceChain chain(gainChain(6.0f), rate, block);
            expect(!chain.isEmpty());
            MasterBus bus;
            bus.setChain(&chain, false);
            bus.prepare(rate, block);
            play(bus, music);

            const auto meters = bus.getMeters();
            expect(meters.original.integratedLufs > MasterBus::silentLufs);
            expectWithinAbsoluteError(meters.mastered.integratedLufs - meters.original.integratedLufs, 6.0f, 0.05f);
        }

        beginTest("Playing the Original (bypass) still meters the mastered path");
        {
            DeviceChain chain(gainChain(6.0f), rate, block);
            MasterBus bus;
            bus.setLevelMatchEnabled(false);
            bus.setChain(&chain, true); // the A/B switch on Original
            bus.prepare(rate, block);
            juce::AudioBuffer<float> heard(2, music.getNumSamples());
            play(bus, music, 1.0f, &heard);

            const auto meters = bus.getMeters();
            expectWithinAbsoluteError(meters.mastered.integratedLufs - meters.original.integratedLufs, 6.0f, 0.05f);

            // What plays is the original, untouched (level matching is off).
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < music.getNumSamples(); ++i)
                    worst = juce::jmax(worst, std::abs(heard.getSample(ch, i) - music.getSample(ch, i)));
            expectLessThan(worst, 1.0e-6f);
        }

        beginTest("An automatic reset drops what played before");
        {
            const auto quietGain = juce::Decibels::decibelsToGain(-20.0f);

            // The quiet passage on its own: what Integrated should read after the reset.
            MasterBus fresh;
            fresh.setChain(nullptr, false);
            fresh.prepare(rate, block);
            play(fresh, music, quietGain);
            const auto expected = fresh.getMeters().mastered.integratedLufs;

            MasterBus bus;
            bus.setChain(nullptr, false);
            bus.prepare(rate, block);
            play(bus, music);
            const auto before = bus.getResetCount();
            bus.requestAutoReset();
            play(bus, music, quietGain);
            expectEquals(static_cast<int>(bus.getResetCount() - before), 1);
            expectWithinAbsoluteError(bus.getMeters().mastered.integratedLufs, expected, 0.05f);

            // Without the reset the loud passage is averaged in.
            MasterBus stale;
            stale.setChain(nullptr, false);
            stale.prepare(rate, block);
            play(stale, music);
            play(stale, music, quietGain);
            expectGreaterThan(stale.getMeters().mastered.integratedLufs - expected, 1.0f);
        }

        beginTest("Automatic resets are rate-limited, and a held request still happens");
        {
            MasterBus bus;
            bus.setChain(nullptr, false);
            bus.prepare(rate, block);
            const auto start = bus.getResetCount();

            // 0.2 s pieces of music.
            juce::AudioBuffer<float> piece(2, juce::roundToInt(rate * 0.2));
            for (int ch = 0; ch < 2; ++ch)
                piece.copyFrom(ch, 0, music, ch, 0, piece.getNumSamples());

            bus.requestAutoReset();
            play(bus, piece);
            expectEquals(static_cast<int>(bus.getResetCount() - start), 1); // the first is at once

            bus.requestAutoReset(); // 0.2 s after the last one: held
            play(bus, piece);       // still only 0.4 s
            expectEquals(static_cast<int>(bus.getResetCount() - start), 1);
            play(bus, piece); // passes 0.5 s: honoured
            expectEquals(static_cast<int>(bus.getResetCount() - start), 2);

            bus.resetMeters(); // a manual reset is never held
            play(bus, piece);
            expectEquals(static_cast<int>(bus.getResetCount() - start), 3);
        }
    }
};

static MasterBusTests masterBusTests;

} // namespace gedit::engine
