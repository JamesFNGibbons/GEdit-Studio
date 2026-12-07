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

#pragma once

#include "UI/Mixer/MeterScale.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace gedit::ui
{

/** The metering half of a mixer channel strip, set beside its volume fader (see layoutBesideFader):
    a dB scale (+6 .. -inf) whose marks line up with the fader's own positions for those values, a
    stereo L/R peak meter on the same scale, a clip light per channel and a numeric peak readout.

    What it shows, exactly as given to setLevels (no smoothing or normalisation here):
    - the bars: the current linear sample-peak level of each channel, on the fader's dB law. The
      engine holds each block's peak and lets it fall back exponentially (see AudioEngine), so the
      attack is instant and only the release is slowed.
    - the peak-hold line: the highest bar level, held for 1.5 s and then falling at 20 dB/s.
    - the clip lights: lit when a channel's level has gone over 0 dBFS (above 1.0 linear); they
      stay lit until the meter is clicked.
    - the readout: the highest level of either channel since the meter was last clicked, in dB to
      one decimal ("-inf" for silence), red when it went over 0 dBFS.

    Owned by its strip. Message thread. */
class ChannelMeter : public juce::Component, public juce::TooltipClient
{
public:
    /** `what` names the signal in the tooltips, e.g. "Track output (post-fader)". */
    explicit ChannelMeter(juce::String what);

    /** Lines the scale and bars up with this fader's travel (+6 dB at its top end, -inf at its
        bottom end). The fader must be styled with MeterScale::faderRange() and outlive the meter. */
    void setFader(const juce::Slider* fader);

    /** New linear sample-peak levels (1 = 0 dBFS; may exceed 1). Call at the owner's refresh rate;
        repaints only if something visible changed. */
    void setLevels(float left, float right);

    /** Clear the clip lights, the peak readout and the peak-hold lines. */
    void resetPeaks();

    /** Width of the scale and the two bars. */
    static int getPreferredWidth() noexcept;

    /** Lay out `fader` and `meter` side by side in `area`: the fader on the left below a row for the
        peak readout, the meter on the right from the readout row down to the fader's bottom. */
    static void layoutBesideFader(juce::Rectangle<int> area, juce::Slider& fader, ChannelMeter& meter);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    struct Layout
    {
        juce::Rectangle<float> readout, scale, bars;
        std::array<juce::Rectangle<float>, 2> clip, bar;
        float top = 0.0f, bottom = 0.0f; // the scale's +6 dB and -inf positions
    };
    Layout computeLayout() const;
    void updateGradient(float top, float bottom);
    void drawScale(juce::Graphics&, const Layout&) const;
    void drawBars(juce::Graphics&, const Layout&) const;
    void drawReadout(juce::Graphics&, const Layout&) const;

    const juce::String what;
    const juce::Slider* fader = nullptr;

    std::array<float, 2> levels{}; // linear, as given
    std::array<MeterScale::PeakHold, 2> holds{};
    std::array<bool, 2> clipped{};
    float maxPeak = 0.0f; // linear, highest of either channel since the last reset

    juce::ColourGradient gradient; // the bar fill, rebuilt when the scale moves
    float gradientTop = -1.0f, gradientBottom = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChannelMeter)
};

} // namespace gedit::ui
