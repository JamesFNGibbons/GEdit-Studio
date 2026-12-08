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

#include <juce_dsp/juce_dsp.h>

#include <vector>

namespace gedit::dsp::analysis
{

/** A live spectrum for display, like the analyser behind an EQ plug-in's curve.

    Each frame takes the newest fftSize samples, applies a Hann window and an FFT, and turns the bin
    magnitudes into dB, scaled so a full-scale sine reads 0 dB. An optional tilt (in dB per octave,
    pivoting at 1 kHz) makes typical music look flat: 4.5 dB/oct is what Pro-Q calls its default. The
    levels are then smoothed with meter ballistics: a fast attack and a slow, steady decay, so peaks
    show at once and fall back gracefully.

    Allocates only in the constructor; process() and the getters are allocation-free. One thread at a
    time (the UI's analyser timer). */
class SpectrumAnalyser
{
public:
    static constexpr int fftOrder = 12;
    static constexpr int fftSize = 1 << fftOrder; ///< samples per frame (4096)
    static constexpr int numBins = fftSize / 2 + 1;
    /** The lowest level reported, dB. */
    static constexpr float floorDb = -120.0f;
    /** The tilt Pro-Q and similar analysers default to. */
    static constexpr float musicTiltDbPerOctave = 4.5f;

    /** How the displayed levels follow the measured ones. */
    struct Ballistics
    {
        float attackSeconds = 0.01f;    ///< time constant of a rise (0: jump straight up)
        float decayDbPerSecond = 30.0f; ///< how fast a level falls
    };

    /** Allocates the FFT and buffers; every level starts at floorDb. */
    SpectrumAnalyser();

    /** The sample rate of the analysed signal (for bin frequencies). */
    void setSampleRate(double newSampleRate) noexcept;
    double getSampleRate() const noexcept { return sampleRate; }

    /** dB per octave added above 1 kHz (and taken off below); 0 for none. */
    void setTilt(float dbPerOctave) noexcept { tiltDbPerOctave = dbPerOctave; }
    float getTilt() const noexcept { return tiltDbPerOctave; }

    void setBallistics(const Ballistics& newBallistics) noexcept { ballistics = newBallistics; }

    /** Drops every level back to floorDb. */
    void reset() noexcept;

    /** Analyses one frame: `samples` holds fftSize samples, oldest first. `elapsedSeconds` is the time
        since the previous frame, for the ballistics. Allocation-free. */
    void process(const float* samples, double elapsedSeconds) noexcept;

    /** Lets every level decay as if a frame of silence had arrived (used while nothing new comes in). */
    void decay(double elapsedSeconds) noexcept;

    /** The smoothed level of `bin` (0 .. numBins - 1), dB. */
    float getBinDb(int bin) const noexcept;

    /** The centre frequency of `bin`, Hz. */
    double getBinFrequency(int bin) const noexcept;

    /** The level to draw for the frequency span [lowHz, highHz] (one pixel column of a log axis): the
        loudest bin in the span, or the level interpolated at its centre when the span is narrower than
        a bin. dB. */
    float getLevelDb(double lowHz, double highHz) const noexcept;

    /** An FFT bin magnitude (from a Hann-windowed frame of fftSize samples) in dB relative to a
        full-scale sine, floored at floorDb. */
    static float magnitudeToDb(float magnitude) noexcept;

    /** The tilt at `frequencyHz`, dB: `dbPerOctave` times the octaves above 1 kHz (negative below).
        Frequencies under 10 Hz count as 10 Hz. */
    static float tiltDb(double frequencyHz, float dbPerOctave) noexcept;

    /** One step of the ballistics: from `previousDb` towards `targetDb` over `elapsedSeconds`. A rise
        moves exponentially with the attack time constant; a fall drops at decayDbPerSecond, never
        below the target. */
    static float smoothLevel(float previousDb, float targetDb, double elapsedSeconds,
                             const Ballistics& ballistics) noexcept;

private:
    void advance(const float* targetDb, double elapsedSeconds) noexcept;

    juce::dsp::FFT fft;
    std::vector<float> window;   // Hann, fftSize
    std::vector<float> work;     // FFT in/out, 2 * fftSize
    std::vector<float> measured; // this frame's levels, numBins
    std::vector<float> smoothed; // displayed levels, numBins
    double sampleRate = 48000.0;
    float tiltDbPerOctave = 0.0f;
    Ballistics ballistics;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumAnalyser)
};

} // namespace gedit::dsp::analysis
