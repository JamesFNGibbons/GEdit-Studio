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

#include "DSP/Restoration/RestorationStage.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <vector>

namespace gedit::dsp
{

/** De-hiss / broadband noise reduction: a short-time spectral attenuator with the Ephraim-Malah
    log-spectral amplitude (MMSE-LSA) gain and decision-directed a-priori SNR.

    - STFT: periodic Hann analysis and synthesis windows, 2048 samples with a hop of 512 at
      44.1/48 kHz (scaled by powers of two for higher rates), overlap-added with the constant
      window-squared sum (1.5) divided out, so unity gain reconstructs the input exactly.
    - Noise profile: estimated continuously by minimum statistics (Martin 2001: a smoothed
      periodogram, its minimum over about 1.5 s tracked in 8 sub-windows, times a bias
      compensation of 2), then made robust against steady tones: every bin is limited to the median
      of its neighbourhood (about 1/9 octave), so a sustained note or hum line is never mistaken for
      noise. Or a fixed profile learned from a noise-only selection (setNoiseProfile).
    - Gain: decision-directed a-priori SNR (alpha 0.98) and G = xi / (1 + xi) * exp(E1(v) / 2).
      The channels share one gain per bin (linked), so the stereo image doesn't wander.
    - Musical-noise suppression: a 5-bin median of the gain across frequency removes isolated
      spectral peaks; in low-SNR bins the gain is also smoothed over time.
    - Strength (0..1): over-subtraction 1 + 1.5 * s, a-priori SNR floor -15 - 15 * s dB and the gain
      floor -4 - 16 * s dB (never below -20 dB).
    - preserveTransients: on a sudden broadband rise, the decision-directed smoothing is bypassed for
      that frame so attacks aren't softened by its lag.

    Latency is the frame size; works hop by hop through RestorationStage. Worker thread. */
class Dehisser : public RestorationStage
{
public:
    Dehisser(float strength, bool preserveTransients, double sampleRate, int numChannelsToUse);
    ~Dehisser() override;

    /** Replaces the automatic estimate with the average noise spectrum of `noiseOnly` (any number of
        channels; at least one frame long, otherwise ignored). Call before processing. */
    void setNoiseProfile(const juce::AudioBuffer<float>& noiseOnly);

    /** The STFT frame size used at `sampleRate`: 2048 at 44.1/48 kHz, doubling per octave above. */
    static int getFrameSizeFor(double sampleRate) noexcept;

protected:
    void processBlock(float* const* work, float* const* out) override;

private:
    void updateNoiseEstimate();

    const int frameSize, hopSize, numBins;
    juce::dsp::FFT fft;
    std::vector<float> window;
    std::vector<std::vector<float>> spectra, accumulators;
    std::vector<double> power, smoothed, subMinimum, ring, rawNoise, noise, profile, previousClean, rawGain, gain,
        smoothedGain, apriori, scratch;
    bool hasProfile = false, keepTransients;
    double overSubtraction, aprioriFloor, gainFloor;
    double recentEnergy = 0.0;
    int framesSeen = 0, framesInSubwindow = 0, ringPosition = 0, ringFilled = 0;
    int subwindowFrames, numSubwindows = 8, warmupFrames;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Dehisser)
};

} // namespace gedit::dsp
