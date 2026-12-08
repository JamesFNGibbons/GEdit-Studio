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

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace gedit::dsp
{
class Effect;
class Parameter;
class ParametricEqEffect;
} // namespace gedit::dsp

namespace gedit::dsp::analysis
{
class SpectrumAnalyser;
}

namespace gedit::ui
{

/** The EQ graph's axes: a log frequency axis (20 Hz to 20 kHz) across `area` and a linear gain axis
    (±rangeDb) down it. Plain maths, no state beyond the numbers. Any thread. */
struct EqGraphMapping
{
    juce::Rectangle<float> area;
    double minHz = 20.0;
    double maxHz = 20000.0;
    float rangeDb = 18.0f;

    float xForFrequency(double hz) const noexcept;
    double frequencyForX(float x) const noexcept;
    float yForGain(float db) const noexcept;
    float gainForY(float y) const noexcept;
};

/** A Pro-Q-style editor for GEdit's 8-band parametric EQ (dsp::ParametricEqEffect), reusable on the
    Master tab and in the EQ's device card.

    - A log frequency axis 20 Hz to 20 kHz and ±18 dB, with a grid and labels.
    - A numbered, coloured node per enabled band. Drag a node to set its frequency and gain; Alt-drag
      or the mouse wheel sets its Q. Double-click a node to reset its gain; double-click empty space
      to switch on the next free band as a Bell there. Right-click a node for its type, slope,
      Stereo/Mid/Side, or to disable or remove it.
    - Each enabled band's own curve drawn faint and filled, and the summed response as a bold line.
    - A hover readout of frequency, gain and Q.
    - Optionally, a live spectrum behind it all: the signal before the EQ (dim) and after the chain
      (bright), from analysers its owner updates (see setSpectra()).

    It changes the effect it was given (an owner's own copy, never one the audio thread plays) and
    reports through the callbacks: a drag, a wheel turn or a menu choice is wrapped in
    onGestureStart/onGestureEnd so the owner can make it one undo step, and onChange follows every
    change so the owner can store the effect's state through model::Edit. Message thread. */
class EqEditor : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr int numBands = 8;
    static constexpr float minQ = 0.1f;
    static constexpr float maxQ = 18.0f;
    static constexpr float defaultQ = 0.707f;
    /** The spectrum's scale: these levels sit at the top and the bottom of the graph. */
    static constexpr float spectrumTopDb = 6.0f;
    static constexpr float spectrumBottomDb = -90.0f;

    /** `eq` must be a dsp::ParametricEqEffect (anything else shows an empty graph) and outlive the
        editor. */
    explicit EqEditor(dsp::Effect& eq);
    ~EqEditor() override;

    std::function<void()> onGestureStart, onGestureEnd;
    /** The effect's parameters changed from this editor. */
    std::function<void()> onChange;

    /** Show the parameters' current values (after an undo, a knob elsewhere...). No callbacks. */
    void refresh();

    /** A device that is switched off draws its curve dimmed. */
    void setDeviceEnabled(bool enabled);

    /** The analysers to draw behind the curve (either may be null; both null: no spectrum). They must
        outlive the editor or be replaced with null first. */
    void setSpectra(const dsp::analysis::SpectrumAnalyser* pre, const dsp::analysis::SpectrumAnalyser* post);
    /** The analysers have new levels: redraw the spectrum. */
    void spectrumUpdated();

    /** Smaller labels and no dB scale, for the device card. */
    void setCompact(bool shouldBeCompact);

    // --- maths, public for tests -----------------------------------------------------------------
    /** A band's node on screen. */
    struct Node
    {
        int band = 0; ///< 0-based
        juce::Point<float> position;
    };
    /** The band whose node is nearest `point` within `radius` pixels, or -1. */
    static int hitTestNode(const std::vector<Node>& nodes, juce::Point<float> point, float radius) noexcept;
    /** Q after a mouse-wheel move of `wheelDeltaY` (JUCE's units; up raises Q, narrowing the band),
        clamped to minQ..maxQ. */
    static float qAfterWheel(float q, float wheelDeltaY) noexcept;
    /** Q after an Alt-drag `pixelsUp` from where it was `startQ`, clamped to minQ..maxQ. */
    static float qAfterDrag(float startQ, float pixelsUp) noexcept;
    /** True for band types that have a gain (Bell, Low Shelf, High Shelf). */
    static bool typeHasGain(int type) noexcept;
    /** True for the cut types, which have a slope. */
    static bool typeHasSlope(int type) noexcept;
    /** "1.20 kHz", "85 Hz". */
    static juce::String formatFrequency(double hz);

    /** The graph's axes for the current size. */
    EqGraphMapping getMapping() const noexcept;
    /** The nodes as drawn (enabled bands only). */
    const std::vector<Node>& getNodes() const noexcept { return nodes; }

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;

    dsp::Parameter* parameter(int band, const char* name) const;
    float valueOf(int band, const char* name) const;
    void set(int band, const char* name, float value);
    bool isBandEnabled(int band) const;
    int nextFreeBand() const;

    void beginEdit();
    void endEdit();
    void changed();
    void showBandMenu(int band);
    void rebuildCurves();
    void rebuildSpectrum();
    void paintGrid(juce::Graphics&, const EqGraphMapping&) const;
    void paintReadout(juce::Graphics&, const EqGraphMapping&) const;

    dsp::Effect& effect;
    dsp::ParametricEqEffect* eq = nullptr;
    const dsp::analysis::SpectrumAnalyser* preSpectrum = nullptr;
    const dsp::analysis::SpectrumAnalyser* postSpectrum = nullptr;

    std::vector<Node> nodes;
    std::vector<juce::Path> bandFills; // one per node, same order
    juce::Path sumLine, preFill, postFill, postLine;
    bool deviceEnabled = true;
    bool compact = false;

    int hoverBand = -1;
    juce::Point<float> hoverPoint;
    bool hovering = false;

    int dragBand = -1;
    bool dragChangedQ = false;
    float dragStartQ = defaultQ;
    juce::Point<float> dragOffset; // node position minus the mouse-down point
    bool wheelGesture = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqEditor)
};

} // namespace gedit::ui
