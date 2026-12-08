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

#include "DSP/Stretch/Stretcher.h"

#include <rubberband/RubberBandStretcher.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace gedit::dsp
{

namespace
{
using RubberBandStretcher = RubberBand::RubberBandStretcher;

/** Rubber Band logs errors to stderr by default; nothing may log on the audio thread. */
struct SilentLogger final : RubberBandStretcher::Logger
{
    void log(const char*) override {}
    void log(const char*, double) override {}
    void log(const char*, double, double) override {}
};

RubberBandStretcher::Options optionsFor(Stretcher::Engine engine) noexcept
{
    // Real-time (streaming) mode for both playback and export, so they run the same code; no worker
    // threads (the renderer is already on the audio thread or a job's thread); the channels processed
    // together, which keeps a stereo image steady.
    RubberBandStretcher::Options options =
        RubberBandStretcher::OptionProcessRealTime | RubberBandStretcher::OptionThreadingNever |
        RubberBandStretcher::OptionChannelsTogether | RubberBandStretcher::OptionFormantShifted;
    if (engine == Stretcher::Engine::finer)
        options |= RubberBandStretcher::OptionEngineFiner;
    else
        options |= RubberBandStretcher::OptionEngineFaster | RubberBandStretcher::OptionPitchHighConsistency;
    return options;
}

/** The input buffer holds at least this much, whatever the block size: Rubber Band can ask for a whole
    analysis window at once. */
constexpr int minInputSamples = 8192;
/** process() gives up (and writes silence) after this many input rounds with no output, so a broken
    stretcher can never hang the audio thread. */
constexpr int maxRoundsWithoutOutput = 256;

constexpr double minTimeRatio = 1.0 / 16.0;
constexpr double maxTimeRatio = 16.0;
constexpr double minPitchScale = 1.0 / 8.0;
constexpr double maxPitchScale = 8.0;
} // namespace

Stretcher::Stretcher() = default;
Stretcher::~Stretcher() = default;

void Stretcher::prepare(int maxBlockSize, int numChannels, double sampleRate, Engine engineToUse)
{
    const auto wantedChannels = juce::jlimit(1, maxChannels, numChannels);
    const auto wantedBlock = juce::jmax(1, maxBlockSize);
    const auto wantedRate = juce::jmax(1.0, std::round(sampleRate));

    if (stretcher != nullptr && wantedChannels == channels && wantedBlock == maxBlock &&
        juce::approximatelyEqual(wantedRate, rate) && engineToUse == engine)
    {
        reset(1.0, 1.0, false);
        return;
    }

    channels = wantedChannels;
    maxBlock = wantedBlock;
    rate = wantedRate;
    engine = engineToUse;
    maxInput = juce::jmax(maxBlock, minInputSamples);

    stretcher = std::make_unique<RubberBandStretcher>(static_cast<size_t>(rate), static_cast<size_t>(channels),
                                                      std::make_shared<SilentLogger>(), optionsFor(engine), 1.0, 1.0);
    stretcher->setMaxProcessSize(static_cast<size_t>(maxInput));

    inputBuffer.setSize(channels, maxInput, false, true, false);
    discardBuffer.setSize(channels, maxInput, false, true, false);
    warmUp();
    reset(1.0, 1.0, false);
}

void Stretcher::warmUp()
{
    // Rubber Band sets up its FFTs lazily, allocating, on the first audio it stretches (and its
    // resampler on the first pitch shift). Feeding silence until output appears does that here, off
    // the audio thread, so a voice's first use in playback (which may come at any seek) never allocates.
    inputBuffer.clear();
    for (const auto pitch : {1.0, 0.75, 1.5})
    {
        reset(1.0, pitch, false);
        for (int attempt = 0; attempt < maxRoundsWithoutOutput && stretcher->available() <= 0; ++attempt)
        {
            const auto required =
                static_cast<int>(juce::jmin(stretcher->getSamplesRequired(), static_cast<size_t>(maxInput)));
            const auto n = juce::jlimit(1, maxInput, required);
            stretcher->process(inputBuffer.getArrayOfReadPointers(), static_cast<size_t>(n), false);
        }
    }
}

int Stretcher::reset(double newTimeRatio, double newPitchScale, bool preserveFormants) noexcept
{
    timeRatio = std::isfinite(newTimeRatio) ? juce::jlimit(minTimeRatio, maxTimeRatio, newTimeRatio) : 1.0;
    pitchScale = std::isfinite(newPitchScale) ? juce::jlimit(minPitchScale, maxPitchScale, newPitchScale) : 1.0;
    formants = preserveFormants;
    leadIn = 0;
    startDelay = 0;
    toDiscard = 0;
    if (stretcher == nullptr)
        return 0;

    stretcher->reset();
    stretcher->setTimeRatio(timeRatio);
    stretcher->setPitchScale(pitchScale);
    stretcher->setFormantOption(formants ? RubberBandStretcher::OptionFormantPreserved
                                         : RubberBandStretcher::OptionFormantShifted);

    // Rubber Band's start pad and start delay depend on the ratios, so they are read after setting them.
    leadIn = static_cast<int>(stretcher->getPreferredStartPad());
    startDelay = static_cast<int>(stretcher->getStartDelay());
    toDiscard = startDelay;
    return leadIn;
}

void Stretcher::setTimeRatio(double newTimeRatio) noexcept
{
    const auto ratio = std::isfinite(newTimeRatio) ? juce::jlimit(minTimeRatio, maxTimeRatio, newTimeRatio) : 1.0;
    if (juce::exactlyEqual(ratio, timeRatio))
        return;
    timeRatio = ratio;
    if (stretcher != nullptr)
        stretcher->setTimeRatio(timeRatio);
}

void Stretcher::process(float* const* output, int numSamples, SampleSource& source) noexcept
{
    int done = 0;
    if (stretcher != nullptr)
    {
        int roundsWithoutOutput = 0;
        while (done < numSamples)
        {
            const auto available = stretcher->available();
            if (available > 0)
            {
                roundsWithoutOutput = 0;
                const bool discarding = toDiscard > 0;
                const auto wanted =
                    discarding ? juce::jmin(toDiscard, discardBuffer.getNumSamples()) : numSamples - done;
                const auto n = juce::jmin(available, wanted);
                for (int ch = 0; ch < channels; ++ch)
                    pointers[static_cast<size_t>(ch)] =
                        discarding ? discardBuffer.getWritePointer(ch) : output[ch] + done;

                const auto got = static_cast<int>(stretcher->retrieve(pointers.data(), static_cast<size_t>(n)));
                if (got <= 0)
                    break;
                if (discarding)
                    toDiscard -= got;
                else
                    done += got;
                continue;
            }

            if (available < 0 || ++roundsWithoutOutput > maxRoundsWithoutOutput)
                break;

            // Feed what Rubber Band asks for (never more than it was prepared for, so it never has to
            // grow its buffers).
            const auto required =
                static_cast<int>(juce::jmin(stretcher->getSamplesRequired(), static_cast<size_t>(maxInput)));
            const auto wanted = juce::jmax(1, required);
            // The source may stop short where its stretch changes (and change it there).
            const auto n = juce::jlimit(1, wanted, source.prepareRead(*this, wanted));
            source.read(inputBuffer.getArrayOfWritePointers(), channels, n);
            stretcher->process(inputBuffer.getArrayOfReadPointers(), static_cast<size_t>(n), false);
        }
    }

    // Whatever couldn't be made (unprepared or a failure) is silence.
    if (done < numSamples)
        for (int ch = 0; ch < juce::jmax(1, channels); ++ch)
            juce::FloatVectorOperations::clear(output[ch] + done, numSamples - done);
}

double Stretcher::pitchScaleFor(double semitones, double cents) noexcept
{
    return std::pow(2.0, (semitones + cents / 100.0) / 12.0);
}

} // namespace gedit::dsp
