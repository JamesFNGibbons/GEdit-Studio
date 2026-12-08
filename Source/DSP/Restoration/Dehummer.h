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

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

namespace gedit::dsp
{

/** What Dehummer::analyseSpectrum found in a power spectrum. */
struct HumEstimate
{
    static constexpr int maxHarmonics = 20;

    /** The mains family, 50 or 60 Hz (or the nominal frequency asked for); 0 if no hum was found. */
    double baseFrequency = 0.0;
    /** The fundamental measured within +-1.2 Hz of the base, in Hz. */
    double fundamental = 0.0;
    /** Sum over the first 6 harmonics of their prominence above 6 dB: how hum-like the spectrum is. */
    double score = 0.0;
    /** Per harmonic k (index k - 1): its peak's height above the local spectral floor, in dB. */
    std::array<double, maxHarmonics> prominenceDb{};
    /** Per harmonic: the power of its peak (the bins within +-4 of it: the main lobe with 2x zero-padding). */
    std::array<double, maxHarmonics> power{};
};

/** De-hum: removes mains hum and its harmonics with a cascade of high-Q notch filters that track the
    hum's frequency.

    - Detection, every second, on a 3 s window centred on the block (1 s before, 1 s ahead): a
      Hann-windowed FFT of the channels' mix (about 0.17 Hz per bin at 44.1 kHz), scored for the
      50 Hz and 60 Hz families by the prominence of their first 6 harmonics over the local floor;
      a family needs at least 2 harmonics 12 dB clear, each a true peak (not a nearby partial's
      window skirt), or nothing is filtered and the output equals the input.
      With humFrequency 0 the family is chosen automatically and locked once clearly found; a
      non-zero humFrequency forces the nominal frequency.
    - Tracking: the fundamental is the prominence-weighted mean of the harmonics' interpolated peak
      frequencies divided by their numbers (parabolic interpolation on log power), so drift of
      +-1 Hz is followed to a few mHz.
    - Filtering: one RBJ notch per harmonic, bandwidth 1.5 + 2.5 * strength Hz plus 0.25 Hz per
      harmonic number, in direct form I (double precision, stable under coefficient updates). Each
      notch is mixed y = x + d (notch(x) - x) with the depth d ramped per sample, so harmonics fade in
      and out without clicks.
    - Strength (0..1): the number of harmonics (3 + 13 * strength, at most up to 990 Hz) and the
      depth (the residual at the notch goes from -20 dB to -60 dB). A harmonic is only notched when
      it stands out of the spectrum (prominence over 9 - 4 * strength dB), so music between hum
      lines is left alone; with a forced humFrequency all harmonics in range are notched.

    Latency 2 s (1 s block + 1 s lookahead). Worker thread. */
class Dehummer : public RestorationStage
{
public:
    Dehummer(float strength, float humFrequency, double sampleRate, int numChannelsToUse);
    ~Dehummer() override;

    /** The fundamental the filters are tuned to (0 until hum is found). */
    double getTrackedFrequency() const noexcept { return trackedFrequency; }

    /** Finds hum in `power` (numBins bins, binHz apart, bin 0 at 0 Hz). `nominal` 0 tries the 50 and
        60 Hz families; otherwise only that one. Prominences and powers are measured for harmonics
        up to `maxHarmonics` below `maxFrequency`. Any thread. */
    static HumEstimate analyseSpectrum(const double* power, int numBins, double binHz, double nominal, int maxHarmonics,
                                       double maxFrequency);

protected:
    void processBlock(float* const* work, float* const* out) override;

private:
    struct Notch
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };
    struct NotchState
    {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    };

    void updateNotches(double fundamental);

    const double rate, forcedFrequency, maxDepth, baseBandwidth, gateDb;
    const int numHarmonics;
    int fftOrder = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> fftBuffer, analysisWindow;
    std::vector<double> spectrum;
    std::array<Notch, HumEstimate::maxHarmonics> notches{};
    std::vector<std::array<NotchState, HumEstimate::maxHarmonics>> states;
    std::array<double, HumEstimate::maxHarmonics> depth{}, targetDepth{};
    double lockedBase = 0.0, trackedFrequency = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Dehummer)
};

} // namespace gedit::dsp
