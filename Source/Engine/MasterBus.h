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

#pragma once

#include "Core/Concurrency/SampleRing.h"
#include "DSP/Mastering/LoudnessMeter.h"
#include "Engine/ArrangementRenderer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>

namespace gedit::engine
{

class DeviceChain;

/** Loudness readings of the master bus for the UI: the mastered output (after the master chain) and
    the original (the mix before it), plus the chain's gain reduction and the level-matching gain the
    A/B switch applies to the original. */
struct MasterMeters
{
    dsp::LoudnessMeter::Reading mastered{};
    dsp::LoudnessMeter::Reading original{};
    float gainReductionDb = 0.0f; ///< 0 or negative
    float levelMatchDb = 0.0f;    ///< gain applied to the original while A/B plays it
};

/** The audio callback's master bus (an ArrangementRenderer MasterProcessor): meters the mix before the
    master chain, runs the chain, meters the result, and plays either the mastered or the original mix
    for the A/B switch, crossfading between them.

    A/B is level-matched: the original is played at the integrated-loudness difference between the two
    (short-term until there is enough audio for an integrated reading), so the louder one doesn't sound
    better just for being louder. The chain keeps running while the original plays, so its meters and
    state stay live and switching back never clicks. Both meters therefore always measure the same
    thing whichever version plays: "mastered" is after the chain, "original" before it.

    The integrated measurements start again by themselves when what they measure changes (playback
    from stop, a different master chain: see requestAutoReset), so they never average in audio from
    before the current chain.

    Owned by AudioEngine's implementation. prepare() runs before the device starts (never during
    processing); processMaster() on the audio thread; the setters and getMeters() from any thread. */
class MasterBus final : public MasterProcessor
{
public:
    /** Starts with silent readings. Message thread. */
    MasterBus();

    /** Allocates for blocks of up to `maxBlockSize` samples. Not while processing. */
    void prepare(double sampleRate, int maxBlockSize);

    /** The chain to run for the next blocks (null: none) and whether A/B plays the original. Set by
        the audio callback from the published snapshot before rendering. Audio thread. */
    void setChain(DeviceChain* chain, bool playOriginal) noexcept
    {
        currentChain = chain;
        originalWanted = playOriginal;
    }

    /** Meters, chain, A/B. Real-time safe. Audio thread. */
    void processMaster(juce::AudioBuffer<float>& mix, int numSamples) noexcept override;

    /** The latest readings. Any thread. */
    MasterMeters getMeters() const noexcept;

    /** Start the loudness measurements again (integrated, range, true peak). Takes effect at the next
        block. Any thread. */
    void resetMeters() noexcept { resetRequested.store(true); }

    /** Start the loudness measurements again because what they measure has changed: playback started
        from stop, or the master chain's devices or settings changed (AudioEngine calls this, the latter
        debounced). Unlike resetMeters() it is rate-limited on the audio thread: at most one automatic
        reset per minAutoResetSeconds of processed audio. A request inside that window is held and
        honoured when the window ends, so the readings always end up measuring only what came after the
        last change. Any thread. */
    void requestAutoReset() noexcept { autoResetRequested.store(true); }

    /** Least audio between two automatic resets, in seconds. */
    static constexpr double minAutoResetSeconds = 0.5;

    /** How many times the measurements have been started again (manual or automatic), so a view can
        clear what it drew from the old readings. Any thread. */
    juce::uint32 getResetCount() const noexcept { return resetCount.load(); }

    /** Level-match the A/B comparison (on by default). Any thread. */
    void setLevelMatchEnabled(bool enabled) noexcept { levelMatch.store(enabled); }
    bool isLevelMatchEnabled() const noexcept { return levelMatch.load(); }

    /** The level-matching gain for two readings: the mastered integrated loudness minus the
        original's (short-term while either has no integrated reading yet), limited to ±24 dB; 0 when
        neither gives a usable difference. Any thread. */
    static float computeLevelMatchDb(const dsp::LoudnessMeter::Reading& mastered,
                                     const dsp::LoudnessMeter::Reading& original) noexcept;

    /** Readings at or below this are silence (the EBU R128 absolute gate). */
    static constexpr float silentLufs = -70.0f;

    // --- the spectrum tap and per-device gain reduction (the Master tab) ---------------------------
    /** Where the spectrum tap listens: the mix going into the master chain, or the chain's output
        (before the A/B switch, so it always shows the mastered signal). */
    enum class TapPoint
    {
        preChain,
        postChain
    };
    /** Samples each tap keeps (mono), enough for a 4096-point analyser with room for big blocks. */
    static constexpr int tapCapacity = 16384;
    /** Devices whose gain reduction is reported one by one (the first this many in the chain). */
    static constexpr int maxMeteredDevices = 16;

    /** Start or stop copying samples into the spectrum taps (off by default, so the audio thread does
        no extra work unless an analyser is showing). Any thread. */
    void setSpectrumTapEnabled(bool enabled) noexcept { tapEnabled.store(enabled); }
    bool isSpectrumTapEnabled() const noexcept { return tapEnabled.load(); }

    /** Copies the newest `numSamples` (mono) samples of a tap into `destination`, oldest first. False if
        there aren't enough yet or the copy was overwritten while it was taken (try again on the next
        frame). Lock-free. Any thread except the audio thread. */
    bool readSpectrumTap(TapPoint point, float* destination, int numSamples) const noexcept;

    /** The sample rate the bus was last prepared for. Any thread. */
    double getSampleRate() const noexcept { return preparedSampleRate.load(); }

    /** The gain reduction of the master device in slot `slotIndex` (dB, 0 or negative) at the last
        block. Any thread. */
    float getDeviceGainReductionDb(int slotIndex) const noexcept;

private:
    using AtomicReading = std::array<std::atomic<float>, 6>;
    static void store(AtomicReading&, const dsp::LoudnessMeter::Reading&) noexcept;
    static dsp::LoudnessMeter::Reading load(const AtomicReading&) noexcept;

    dsp::LoudnessMeter originalMeter, masteredMeter;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> originalMix{0.0f}; // 0 = mastered, 1 = original
    juce::SmoothedValue<float> matchGain{1.0f};   // linear gain on the original
    DeviceChain* currentChain = nullptr;
    bool originalWanted = false;
    // Audio thread: samples processed since the last reset, and the rate limit for automatic ones.
    juce::int64 samplesSinceReset = 0;
    juce::int64 minAutoResetSamples = 0;

    AtomicReading masteredReading{}, originalReading{};
    std::atomic<float> gainReduction{0.0f}, levelMatchDb{0.0f};
    std::atomic<bool> levelMatch{true}, resetRequested{false}, autoResetRequested{false};
    std::atomic<juce::uint32> resetCount{0};

    void tapSamples(core::SampleRing& ring, const juce::AudioBuffer<float>& buffer, int numSamples) noexcept;
    void storeDeviceGainReduction() noexcept;

    core::SampleRing preTap{tapCapacity}, postTap{tapCapacity};
    std::atomic<bool> tapEnabled{false};
    std::atomic<double> preparedSampleRate{48000.0};
    std::array<std::atomic<float>, maxMeteredDevices> deviceGainReduction{};
};

} // namespace gedit::engine
