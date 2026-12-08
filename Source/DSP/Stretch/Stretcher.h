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

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <memory>

namespace RubberBand
{
class RubberBandStretcher;
}

namespace gedit::dsp
{

/** Time-stretching and pitch-shifting for one stream of audio: a real-time-safe wrapper around the
    Rubber Band Library's RubberBandStretcher (in its real-time mode).

    The stretcher pulls its input through a SampleSource, so the caller decides where the audio comes
    from (the renderer reads a clip's source file at the position the stretch has reached). Output is
    sample-aligned with that input: after reset() the caller's source starts getLeadIn() input samples
    before the sample that should be heard first, and the stretcher drops the first getStartDelay()
    samples of its output, so output sample 0 is input sample getLeadIn() stretched. These are
    Rubber Band's recommended start pad and start delay, so the stretcher's latency is compensated.

    Used by engine::ArrangementRenderer for warped and transposed clips (one per clip playing, from a
    pool in engine::RenderScratch). prepare() allocates, on any thread but the audio thread; reset()
    and process() never allocate, lock or log, so they run on the audio thread. One thread at a time. */
class Stretcher
{
public:
    /** Rubber Band's two engines. */
    enum class Engine
    {
        faster, ///< R2: lighter on the CPU, a little smeared on transients
        finer   ///< R3: the best quality; export always uses it, playback unless the setting says otherwise
    };

    /** Where the stretcher's input comes from. */
    struct SampleSource
    {
        virtual ~SampleSource() = default;
        /** Write the next `numSamples` input samples of each channel to `channels[0..numChannels)`
            (silence past the end of the audio). Called from inside process(), so real-time safe. */
        virtual void read(float* const* channels, int numChannels, int numSamples) noexcept = 0;
        /** Called before each read() with the number of input samples the stretcher wants next:
            returns how many to read now (at least 1, at most that). A source whose stretch changes
            part-way (a clip's warp markers) reads up to the change and calls setTimeRatio() on
            `target` there, so the stream carries on without starting again. Called from inside
            process(), so real-time safe. By default the whole amount is read at the current ratio. */
        virtual int prepareRead(Stretcher& target, int numSamples) noexcept
        {
            juce::ignoreUnused(target);
            return numSamples;
        }
    };

    /** The most channels a stretcher handles. */
    static constexpr int maxChannels = 2;

    Stretcher();
    ~Stretcher();
    Stretcher(const Stretcher&) = delete;
    Stretcher& operator=(const Stretcher&) = delete;

    /** Create the Rubber Band instance and its buffers for `numChannels` (1 or 2) channels at
        `sampleRate`, for process() calls of up to `maxBlockSize` output samples. Allocates: not on
        the audio thread. Calling it again with the same settings keeps the instance. */
    void prepare(int maxBlockSize, int numChannels, double sampleRate, Engine engineToUse = Engine::finer);

    /** True once prepare() has made a stretcher. Any thread. */
    bool isPrepared() const noexcept { return stretcher != nullptr; }
    Engine getEngine() const noexcept { return engine; }
    int getNumChannels() const noexcept { return channels; }
    int getMaxBlockSize() const noexcept { return maxBlock; }

    /** Start a new stream (after a seek, a loop wrap or a change of clip): clear everything buffered
        and set the stretch. `newTimeRatio` is output length / input length (2 = twice as long, so half
        the speed), `newPitchScale` the frequency ratio (2 = an octave up), and `preserveFormants`
        keeps the timbre of voices when the pitch moves. Returns getLeadIn(). Audio thread; doesn't
        allocate. */
    int reset(double newTimeRatio, double newPitchScale, bool preserveFormants) noexcept;

    /** Change the time ratio mid-stream, without starting again (Rubber Band's real-time mode allows
        it at any time): the stretch changes smoothly from the input fed after this call, with no
        click. Nothing happens if the ratio is unchanged. Audio thread (typically from a SampleSource's
        prepareRead()); doesn't allocate. */
    void setTimeRatio(double newTimeRatio) noexcept;

    /** Write `numSamples` (at most the prepared maxBlockSize) stretched samples to `output` (one
        pointer per prepared channel), pulling as much input from `source` as that takes. Writes
        silence if the stretcher isn't prepared. Audio thread; doesn't allocate. */
    void process(float* const* output, int numSamples, SampleSource& source) noexcept;

    /** Input samples to supply, after reset(), before the first one that should be heard. */
    int getLeadIn() const noexcept { return leadIn; }
    /** Output samples dropped after reset() so the output lines up with its input: the stretcher's
        latency, compensated inside process(). */
    int getStartDelay() const noexcept { return startDelay; }

    /** The stretch set by the last reset(). */
    double getTimeRatio() const noexcept { return timeRatio; }
    double getPitchScale() const noexcept { return pitchScale; }
    bool getPreserveFormants() const noexcept { return formants; }

    /** Semitones and cents as a frequency ratio: 2^((semitones + cents / 100) / 12). Any thread. */
    static double pitchScaleFor(double semitones, double cents = 0.0) noexcept;

private:
    /** Runs a little silence through the new stretcher (prepare() only). */
    void warmUp();

    std::unique_ptr<RubberBand::RubberBandStretcher> stretcher;
    juce::AudioBuffer<float> inputBuffer;   ///< input pulled from the source, maxInput samples
    juce::AudioBuffer<float> discardBuffer; ///< where the start delay is retrieved to
    std::array<float*, maxChannels> pointers{};
    Engine engine = Engine::finer;
    int channels = 0;
    int maxBlock = 0;
    int maxInput = 0;
    double rate = 0.0;

    double timeRatio = 1.0;
    double pitchScale = 1.0;
    bool formants = false;
    int leadIn = 0;
    int startDelay = 0;
    int toDiscard = 0;
};

} // namespace gedit::dsp
