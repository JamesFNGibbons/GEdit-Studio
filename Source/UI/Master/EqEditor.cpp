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

#include "UI/Master/EqEditor.h"

#include "DSP/Analysis/SpectrumAnalyser.h"
#include "DSP/Framework/Effect.h"
#include "DSP/Mastering/ParametricEqEffect.h"
#include "UI/Theme.h"

#include <cmath>
#include <iterator>

namespace gedit::ui
{

namespace
{
constexpr int curveStep = 2;        // pixels between curve points
constexpr int wheelGestureMs = 400; // a pause this long ends a mouse-wheel gesture
constexpr float wheelOctavesPerUnit = 4.0f;
constexpr float dragPixelsPerOctave = 40.0f;
constexpr float labelMargin = 3.0f;
constexpr int typeCount = 6;

const char* const typeNames[typeCount] = {"Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch"};
const char* const slopeNames[3] = {"12 dB/oct", "24 dB/oct", "48 dB/oct"};
const char* const modeNames[3] = {"Stereo", "Mid", "Side"};
const char* const bandFields[] = {"enabled", "type", "freq", "gain", "q", "slope", "mode"};

constexpr double gridFrequencies[] = {30.0,   40.0,   50.0,   60.0,   70.0,   80.0,   90.0,  200.0,
                                      300.0,  400.0,  500.0,  600.0,  700.0,  800.0,  900.0, 2000.0,
                                      3000.0, 4000.0, 5000.0, 6000.0, 7000.0, 8000.0, 9000.0};
constexpr double majorFrequencies[] = {100.0, 1000.0, 10000.0};

juce::String signedDb(float db)
{
    const auto text = juce::String(std::abs(db), 1);
    if (db > 0.05f)
        return "+" + text + " dB";
    if (db < -0.05f)
        return juce::String::fromUTF8("\xe2\x88\x92") + text + " dB";
    return "0.0 dB";
}
} // namespace

// --- EqGraphMapping ------------------------------------------------------------------------------
float EqGraphMapping::xForFrequency(double hz) const noexcept
{
    const auto proportion = std::log(juce::jmax(1.0e-6, hz) / minHz) / std::log(maxHz / minHz);
    return area.getX() + static_cast<float>(proportion) * area.getWidth();
}

double EqGraphMapping::frequencyForX(float x) const noexcept
{
    const auto proportion = static_cast<double>((x - area.getX()) / juce::jmax(1.0f, area.getWidth()));
    return minHz * std::pow(maxHz / minHz, proportion);
}

float EqGraphMapping::yForGain(float db) const noexcept
{
    return area.getY() + (rangeDb - db) / (2.0f * rangeDb) * area.getHeight();
}

float EqGraphMapping::gainForY(float y) const noexcept
{
    return rangeDb - (y - area.getY()) / juce::jmax(1.0f, area.getHeight()) * 2.0f * rangeDb;
}

// --- EqEditor ------------------------------------------------------------------------------------
EqEditor::EqEditor(dsp::Effect& e) : effect(e), eq(dynamic_cast<dsp::ParametricEqEffect*>(&e))
{
    jassert(eq != nullptr); // the editor knows GEdit's 8-band EQ only
    setTooltip("Drag a band to set its frequency and gain; wheel or Alt-drag for Q. Double-click empty space "
               "to add a band, double-click a band to reset its gain. Right-click a band for its type, slope "
               "and Stereo/Mid/Side.");
    setRepaintsOnMouseActivity(false);
    refresh();
}

EqEditor::~EqEditor()
{
    stopTimer();
    if (wheelGesture || dragBand >= 0)
        endEdit();
}

void EqEditor::refresh()
{
    rebuildCurves();
    repaint();
}

void EqEditor::setDeviceEnabled(bool enabled)
{
    if (deviceEnabled != enabled)
    {
        deviceEnabled = enabled;
        repaint();
    }
}

void EqEditor::setSpectra(const dsp::analysis::SpectrumAnalyser* pre, const dsp::analysis::SpectrumAnalyser* post)
{
    preSpectrum = pre;
    postSpectrum = post;
    rebuildSpectrum();
    repaint();
}

void EqEditor::spectrumUpdated()
{
    rebuildSpectrum();
    repaint();
}

void EqEditor::setCompact(bool shouldBeCompact)
{
    compact = shouldBeCompact;
    repaint();
}

// --- maths ---------------------------------------------------------------------------------------
int EqEditor::hitTestNode(const std::vector<Node>& candidates, juce::Point<float> point, float radius) noexcept
{
    int best = -1;
    auto bestDistance = radius;
    for (const auto& node : candidates)
    {
        const auto distance = node.position.getDistanceFrom(point);
        if (distance <= bestDistance)
        {
            bestDistance = distance;
            best = node.band;
        }
    }
    return best;
}

float EqEditor::qAfterWheel(float q, float wheelDeltaY) noexcept
{
    return juce::jlimit(minQ, maxQ, q * std::exp2(wheelDeltaY * wheelOctavesPerUnit));
}

float EqEditor::qAfterDrag(float startQ, float pixelsUp) noexcept
{
    return juce::jlimit(minQ, maxQ, startQ * std::exp2(pixelsUp / dragPixelsPerOctave));
}

bool EqEditor::typeHasGain(int type) noexcept { return type >= 0 && type <= 2; }

bool EqEditor::typeHasSlope(int type) noexcept { return type == 3 || type == 4; }

juce::String EqEditor::formatFrequency(double hz)
{
    if (hz >= 1000.0)
        return juce::String(hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz";
    return juce::String(juce::roundToInt(hz)) + " Hz";
}

EqGraphMapping EqEditor::getMapping() const noexcept
{
    EqGraphMapping mapping;
    mapping.area = getLocalBounds().toFloat();
    mapping.rangeDb = theme::eqEditorRangeDb;
    return mapping;
}

// --- parameters ----------------------------------------------------------------------------------
dsp::Parameter* EqEditor::parameter(int band, const char* name) const
{
    if (eq == nullptr || band < 0 || band >= numBands)
        return nullptr;
    return effect.parameters().find(dsp::ParametricEqEffect::bandParameterId(band, name));
}

float EqEditor::valueOf(int band, const char* name) const
{
    const auto* p = parameter(band, name);
    return p != nullptr ? p->getValue() : 0.0f;
}

void EqEditor::set(int band, const char* name, float value)
{
    if (auto* p = parameter(band, name))
        p->setValue(value);
}

bool EqEditor::isBandEnabled(int band) const { return valueOf(band, "enabled") > 0.5f; }

int EqEditor::nextFreeBand() const
{
    for (int band = 0; band < numBands; ++band)
        if (!isBandEnabled(band))
            return band;
    return -1;
}

void EqEditor::beginEdit()
{
    if (onGestureStart)
        onGestureStart();
}

void EqEditor::endEdit()
{
    if (onGestureEnd)
        onGestureEnd();
}

void EqEditor::changed()
{
    rebuildCurves();
    repaint();
    if (onChange)
        onChange();
}

// --- curves --------------------------------------------------------------------------------------
void EqEditor::resized()
{
    rebuildCurves();
    rebuildSpectrum();
}

void EqEditor::rebuildCurves()
{
    nodes.clear();
    sumLine.clear();
    const auto mapping = getMapping();
    const auto width = getWidth();
    if (eq == nullptr || width <= 1)
    {
        bandFills.clear();
        return;
    }

    for (int band = 0; band < numBands; ++band)
    {
        if (!isBandEnabled(band))
            continue;
        const auto type = juce::roundToInt(valueOf(band, "type"));
        const auto hz = static_cast<double>(valueOf(band, "freq"));
        const auto gain =
            typeHasGain(type) ? juce::jlimit(-mapping.rangeDb, mapping.rangeDb, valueOf(band, "gain")) : 0.0f;
        nodes.push_back({band, {mapping.xForFrequency(hz), mapping.yForGain(gain)}});
    }

    bandFills.resize(nodes.size());
    const auto zeroY = mapping.yForGain(0.0f);
    const auto clampY = [&mapping](float y)
    { return juce::jlimit(mapping.area.getY() - 2.0f, mapping.area.getBottom() + 2.0f, y); };

    for (size_t i = 0; i < nodes.size(); ++i)
    {
        auto& fill = bandFills[i];
        fill.clear();
        fill.startNewSubPath(0.0f, zeroY);
        for (int x = 0; x <= width; x += curveStep)
        {
            const auto hz = mapping.frequencyForX(static_cast<float>(x));
            fill.lineTo(static_cast<float>(x), clampY(mapping.yForGain(eq->getBandResponseDb(nodes[i].band, hz))));
        }
        fill.lineTo(static_cast<float>(width), zeroY);
        fill.closeSubPath();
    }

    for (int x = 0; x <= width; x += curveStep)
    {
        const auto hz = mapping.frequencyForX(static_cast<float>(x));
        const auto y = clampY(mapping.yForGain(eq->getResponseDb(hz)));
        if (x == 0)
            sumLine.startNewSubPath(0.0f, y);
        else
            sumLine.lineTo(static_cast<float>(x), y);
    }
}

void EqEditor::rebuildSpectrum()
{
    preFill.clear();
    postFill.clear();
    postLine.clear();
    const auto width = getWidth();
    if (width <= 1)
        return;
    const auto mapping = getMapping();
    const auto bottom = mapping.area.getBottom();
    const auto yFor = [&mapping](float db)
    {
        const auto proportion = (spectrumTopDb - db) / (spectrumTopDb - spectrumBottomDb);
        return mapping.area.getY() + juce::jlimit(0.0f, 1.0f, proportion) * mapping.area.getHeight();
    };

    const auto build = [&](const dsp::analysis::SpectrumAnalyser& analyser, juce::Path& fill, juce::Path* line)
    {
        fill.startNewSubPath(0.0f, bottom);
        for (int x = 0; x <= width; x += curveStep)
        {
            const auto low = mapping.frequencyForX(static_cast<float>(x) - 0.5f * static_cast<float>(curveStep));
            const auto high = mapping.frequencyForX(static_cast<float>(x) + 0.5f * static_cast<float>(curveStep));
            const auto y = yFor(analyser.getLevelDb(low, high));
            fill.lineTo(static_cast<float>(x), y);
            if (line != nullptr)
            {
                if (x == 0)
                    line->startNewSubPath(0.0f, y);
                else
                    line->lineTo(static_cast<float>(x), y);
            }
        }
        fill.lineTo(static_cast<float>(width), bottom);
        fill.closeSubPath();
    };

    if (preSpectrum != nullptr)
        build(*preSpectrum, preFill, nullptr);
    if (postSpectrum != nullptr)
        build(*postSpectrum, postFill, &postLine);
}

// --- painting ------------------------------------------------------------------------------------
void EqEditor::paint(juce::Graphics& g)
{
    const auto mapping = getMapping();
    g.setColour(theme::eqEditorBackground);
    g.fillRoundedRectangle(mapping.area, theme::cornerRadius);

    paintGrid(g, mapping);

    if (!preFill.isEmpty())
    {
        g.setColour(theme::eqSpectrumPre);
        g.fillPath(preFill);
    }
    if (!postFill.isEmpty())
    {
        g.setColour(theme::eqSpectrumPost);
        g.fillPath(postFill);
        g.setColour(theme::eqSpectrumPostLine);
        g.strokePath(postLine, juce::PathStrokeType(1.0f));
    }

    const auto dim = deviceEnabled && isEnabled() ? 1.0f : 0.45f;
    for (size_t i = 0; i < nodes.size() && i < bandFills.size(); ++i)
    {
        const auto colour = theme::eqBandColour(nodes[i].band);
        g.setColour(colour.withAlpha(theme::eqBandFillAlpha * dim));
        g.fillPath(bandFills[i]);
    }

    g.setColour(deviceEnabled && isEnabled() ? theme::eqEditorCurve : theme::eqEditorCurveOff);
    g.strokePath(sumLine, juce::PathStrokeType(theme::eqCurveThickness, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    // The nodes, numbered.
    g.setFont(theme::font(theme::eqNodeFontHeight, true));
    for (const auto& node : nodes)
    {
        const auto active = node.band == hoverBand || node.band == dragBand;
        const auto radius = theme::eqNodeRadius + (active ? 1.5f : 0.0f);
        const auto circle = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(node.position);
        g.setColour(theme::eqBandColour(node.band).withMultipliedAlpha(dim));
        g.fillEllipse(circle);
        if (active)
        {
            g.setColour(theme::eqNodeOutline);
            g.drawEllipse(circle, 1.5f);
        }
        g.setColour(theme::eqNodeText);
        g.drawText(juce::String(node.band + 1), circle, juce::Justification::centred, false);
    }

    paintReadout(g, mapping);
}

void EqEditor::paintGrid(juce::Graphics& g, const EqGraphMapping& mapping) const
{
    const auto top = mapping.area.getY();
    const auto bottom = mapping.area.getBottom();
    const auto left = mapping.area.getX();
    const auto right = mapping.area.getRight();

    g.setColour(theme::eqEditorGrid);
    for (const auto hz : gridFrequencies)
        g.drawVerticalLine(juce::roundToInt(mapping.xForFrequency(hz)), top, bottom);
    for (const auto db : {-12.0f, -6.0f, 6.0f, 12.0f})
        g.drawHorizontalLine(juce::roundToInt(mapping.yForGain(db)), left, right);

    g.setColour(theme::eqEditorGridStrong);
    for (const auto hz : majorFrequencies)
        g.drawVerticalLine(juce::roundToInt(mapping.xForFrequency(hz)), top, bottom);
    g.drawHorizontalLine(juce::roundToInt(mapping.yForGain(0.0f)), left, right);

    // Labels: frequencies along the bottom, gains down the right edge.
    static const juce::String frequencyLabels[] = {"50", "100", "200", "500", "1k", "2k", "5k", "10k"};
    static constexpr double labelFrequencies[] = {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0};
    static const juce::String gainLabels[] = {"+12", "+6", "0", "-6", "-12"};
    static constexpr float labelGains[] = {12.0f, 6.0f, 0.0f, -6.0f, -12.0f};

    g.setColour(theme::eqEditorLabel);
    g.setFont(theme::font(theme::eqEditorLabelFontHeight));
    const auto labelHeight = theme::eqEditorLabelFontHeight + 2.0f;
    for (size_t i = 0; i < std::size(labelFrequencies); ++i)
    {
        if (compact && (i % 2) == 0)
            continue;
        const auto x = mapping.xForFrequency(labelFrequencies[i]);
        g.drawText(frequencyLabels[i],
                   juce::Rectangle<float>(x + labelMargin, bottom - labelHeight - 1.0f, 30.0f, labelHeight),
                   juce::Justification::centredLeft, false);
    }
    if (compact)
        return;
    for (size_t i = 0; i < std::size(labelGains); ++i)
    {
        const auto y = mapping.yForGain(labelGains[i]);
        g.drawText(gainLabels[i],
                   juce::Rectangle<float>(right - 26.0f - labelMargin, y - labelHeight, 26.0f, labelHeight),
                   juce::Justification::bottomRight, false);
    }
}

void EqEditor::paintReadout(juce::Graphics& g, const EqGraphMapping& mapping) const
{
    if (!hovering && dragBand < 0)
        return;

    // Formatted here because it only shows while the mouse is over the graph.
    juce::String text;
    const auto band = dragBand >= 0 ? dragBand : hoverBand;
    if (band >= 0)
    {
        const auto type = juce::roundToInt(valueOf(band, "type"));
        text << juce::String(band + 1) << "  " << formatFrequency(static_cast<double>(valueOf(band, "freq")));
        if (typeHasGain(type))
            text << "  " << signedDb(valueOf(band, "gain"));
        if (typeHasSlope(type))
            text << "  " << slopeNames[juce::jlimit(0, 2, juce::roundToInt(valueOf(band, "slope")))];
        text << "  Q " << juce::String(valueOf(band, "q"), 2);
    }
    else
    {
        text << formatFrequency(mapping.frequencyForX(hoverPoint.x)) << "  "
             << signedDb(mapping.gainForY(hoverPoint.y));
    }

    const auto font = theme::font(theme::eqEditorLabelFontHeight + 0.5f);
    const auto width = juce::GlyphArrangement::getStringWidth(font, text) + 12.0f;
    const auto height = theme::eqEditorLabelFontHeight + 8.0f;
    auto box = juce::Rectangle<float>(width, height).withPosition(hoverPoint.x + 12.0f, hoverPoint.y - height - 8.0f);
    if (box.getRight() > mapping.area.getRight() - 2.0f)
        box.setX(hoverPoint.x - width - 12.0f);
    if (box.getY() < mapping.area.getY() + 2.0f)
        box.setY(hoverPoint.y + 12.0f);

    g.setColour(theme::eqEditorReadout);
    g.fillRoundedRectangle(box, theme::cornerRadius);
    g.setColour(band >= 0 ? theme::eqBandColour(band) : theme::eqEditorReadoutText);
    g.setFont(font);
    g.drawText(text, box, juce::Justification::centred, false);
}

// --- mouse ---------------------------------------------------------------------------------------
void EqEditor::mouseMove(const juce::MouseEvent& e)
{
    hovering = true;
    hoverPoint = e.position;
    hoverBand = hitTestNode(nodes, e.position, theme::eqNodeHitRadius);
    repaint();
}

void EqEditor::mouseExit(const juce::MouseEvent&)
{
    hovering = false;
    hoverBand = -1;
    repaint();
}

void EqEditor::mouseDown(const juce::MouseEvent& e)
{
    const auto band = hitTestNode(nodes, e.position, theme::eqNodeHitRadius);
    if (band < 0 || !isEnabled())
        return;
    if (e.mods.isPopupMenu())
    {
        showBandMenu(band);
        return;
    }
    for (const auto& node : nodes)
        if (node.band == band)
            dragOffset = node.position - e.position;
    dragBand = band;
    dragStartQ = valueOf(band, "q");
    dragChangedQ = false;
    beginEdit();
    repaint();
}

void EqEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (dragBand < 0)
        return;
    const auto mapping = getMapping();
    if (e.mods.isAltDown())
    {
        set(dragBand, "q", qAfterDrag(dragStartQ, static_cast<float>(-e.getDistanceFromDragStartY())));
        dragChangedQ = true;
    }
    else
    {
        const auto target = e.position + dragOffset;
        const auto hz = juce::jlimit(mapping.minHz, mapping.maxHz, mapping.frequencyForX(target.x));
        set(dragBand, "freq", static_cast<float>(hz));
        if (typeHasGain(juce::roundToInt(valueOf(dragBand, "type"))))
            set(dragBand, "gain", juce::jlimit(-mapping.rangeDb, mapping.rangeDb, mapping.gainForY(target.y)));
    }
    hovering = true;
    hoverPoint = e.position;
    changed();
}

void EqEditor::mouseUp(const juce::MouseEvent&)
{
    if (dragBand < 0)
        return;
    dragBand = -1;
    endEdit();
    repaint();
}

void EqEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!isEnabled() || eq == nullptr || e.mods.isPopupMenu())
        return;
    const auto mapping = getMapping();
    const auto band = hitTestNode(nodes, e.position, theme::eqNodeHitRadius);
    beginEdit();
    if (band >= 0)
    {
        set(band, "gain", 0.0f);
    }
    else
    {
        const auto freeBand = nextFreeBand();
        if (freeBand < 0)
        {
            endEdit();
            return;
        }
        set(freeBand, "type", 0.0f); // Bell
        set(freeBand, "freq",
            static_cast<float>(juce::jlimit(mapping.minHz, mapping.maxHz, mapping.frequencyForX(e.position.x))));
        set(freeBand, "gain", juce::jlimit(-mapping.rangeDb, mapping.rangeDb, mapping.gainForY(e.position.y)));
        set(freeBand, "q", defaultQ);
        set(freeBand, "enabled", 1.0f);
        hoverBand = freeBand;
    }
    changed();
    endEdit();
}

void EqEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto band = hitTestNode(nodes, e.position, theme::eqNodeHitRadius * 1.5f);
    if (band < 0 || !isEnabled())
    {
        Component::mouseWheelMove(e, wheel); // let a viewport scroll
        return;
    }
    if (!wheelGesture)
    {
        wheelGesture = true;
        beginEdit();
    }
    const auto delta = wheel.isReversed ? -wheel.deltaY : wheel.deltaY;
    set(band, "q", qAfterWheel(valueOf(band, "q"), delta));
    hoverBand = band;
    hovering = true;
    hoverPoint = e.position;
    changed();
    startTimer(wheelGestureMs);
}

void EqEditor::timerCallback()
{
    stopTimer();
    if (wheelGesture)
    {
        wheelGesture = false;
        endEdit();
    }
}

void EqEditor::showBandMenu(int band)
{
    const auto type = juce::roundToInt(valueOf(band, "type"));
    const auto slope = juce::roundToInt(valueOf(band, "slope"));
    const auto mode = juce::roundToInt(valueOf(band, "mode"));

    juce::PopupMenu typeMenu, slopeMenu, modeMenu, menu;
    for (int i = 0; i < typeCount; ++i)
        typeMenu.addItem(100 + i, typeNames[i], true, i == type);
    for (int i = 0; i < 3; ++i)
        slopeMenu.addItem(200 + i, slopeNames[i], typeHasSlope(type), i == slope);
    for (int i = 0; i < 3; ++i)
        modeMenu.addItem(300 + i, modeNames[i], true, i == mode);
    menu.addSectionHeader("Band " + juce::String(band + 1));
    menu.addSubMenu("Type", typeMenu);
    menu.addSubMenu("Slope", slopeMenu, typeHasSlope(type));
    menu.addSubMenu("Channels", modeMenu);
    menu.addSeparator();
    menu.addItem(1, "Disable band (keep its settings)");
    menu.addItem(2, "Remove band (reset it)");

    juce::Component::SafePointer<EqEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(),
                       [safe, band](int result)
                       {
                           if (safe == nullptr || result == 0)
                               return;
                           auto& self = *safe;
                           self.beginEdit();
                           if (result >= 100 && result < 100 + typeCount)
                               self.set(band, "type", static_cast<float>(result - 100));
                           else if (result >= 200 && result < 203)
                               self.set(band, "slope", static_cast<float>(result - 200));
                           else if (result >= 300 && result < 303)
                               self.set(band, "mode", static_cast<float>(result - 300));
                           else if (result == 1)
                               self.set(band, "enabled", 0.0f);
                           else if (result == 2)
                           {
                               for (const auto* field : bandFields)
                                   if (auto* p = self.parameter(band, field))
                                       p->resetToDefault();
                               self.set(band, "enabled", 0.0f);
                           }
                           self.hoverBand = -1;
                           self.changed();
                           self.endEdit();
                       });
}

} // namespace gedit::ui
