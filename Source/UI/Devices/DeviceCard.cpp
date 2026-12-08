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

#include "UI/Devices/DeviceCard.h"

#include "DSP/Mastering/ParametricEqEffect.h"
#include "Engine/DeviceChain.h"
#include "Engine/Mastering/EqResponse.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "UI/Master/EqEditor.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

// =============================================================================================
/** An EQ's frequency response, 20 Hz to 20 kHz on a log axis and ±12 dB, with a dot per band. The
    path is rebuilt in update() so paint() doesn't allocate. */
class DeviceCard::EqCurve : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit EqCurve(const dsp::Effect& e) : eq(e)
    {
        setTooltip("The EQ's frequency response, worked out from its band settings.");
        setInterceptsMouseClicks(false, false);
    }

    void update()
    {
        bands = engine::mastering::readEqBands(eq);
        rebuild();
        repaint();
    }

    void resized() override { rebuild(); }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(theme::eqCurveBackground);
        g.fillRoundedRectangle(bounds, theme::cornerRadius);

        g.setColour(theme::eqCurveGrid);
        for (const auto hz : {100.0, 1000.0, 10000.0})
            g.drawVerticalLine(juce::roundToInt(xFor(hz)), 0.0f, bounds.getHeight());
        for (const auto db : {-6.0f, 6.0f})
            g.drawHorizontalLine(juce::roundToInt(yFor(db)), 0.0f, bounds.getWidth());
        g.setColour(theme::eqCurveZero);
        g.drawHorizontalLine(juce::roundToInt(yFor(0.0f)), 0.0f, bounds.getWidth());

        g.setColour(theme::eqCurveFill);
        g.fillPath(fill);
        g.setColour(enabled ? theme::eqCurveLine : theme::eqCurveLine.withAlpha(0.4f));
        g.strokePath(line, juce::PathStrokeType(1.5f));

        g.setColour(theme::eqCurveBandDot);
        for (const auto& dot : dots)
            g.fillEllipse(dot.getX() - 2.5f, dot.getY() - 2.5f, 5.0f, 5.0f);
    }

    bool enabled = true;

private:
    static constexpr double minHz = 20.0, maxHz = 20000.0;
    static constexpr float rangeDb = 12.0f;

    float xFor(double hz) const noexcept
    {
        return static_cast<float>(std::log(hz / minHz) / std::log(maxHz / minHz)) * static_cast<float>(getWidth());
    }
    float yFor(float db) const noexcept
    {
        const auto proportion = (rangeDb - juce::jlimit(-rangeDb, rangeDb, db)) / (2.0f * rangeDb);
        return proportion * static_cast<float>(getHeight());
    }

    void rebuild()
    {
        line.clear();
        fill.clear();
        dots.clear();
        const auto width = getWidth();
        if (width <= 1)
            return;
        for (int x = 0; x <= width; x += 2)
        {
            const auto hz = minHz * std::pow(maxHz / minHz, static_cast<double>(x) / static_cast<double>(width));
            const auto y = yFor(engine::mastering::eqResponseDb(bands, hz));
            if (x == 0)
            {
                line.startNewSubPath(0.0f, y);
                fill.startNewSubPath(0.0f, yFor(0.0f));
                fill.lineTo(0.0f, y);
            }
            else
            {
                line.lineTo(static_cast<float>(x), y);
                fill.lineTo(static_cast<float>(x), y);
            }
        }
        fill.lineTo(static_cast<float>(width), yFor(0.0f));
        fill.closeSubPath();

        for (const auto& band : bands)
            if (band.enabled)
                dots.push_back({xFor(static_cast<double>(band.frequencyHz)),
                                yFor(engine::mastering::eqResponseDb(bands, static_cast<double>(band.frequencyHz)))});
    }

    const dsp::Effect& eq;
    std::vector<engine::mastering::EqBand> bands;
    juce::Path line, fill;
    std::vector<juce::Point<float>> dots;
};

// =============================================================================================
DeviceCard::DeviceCard(model::Edit& e, model::ChainTarget t, const model::EffectSlot& slot,
                       const dsp::EffectRegistry& registry)
    : edit(e),
      target(t),
      slotId(slot.id),
      typeId(slot.typeId),
      power("", theme::devicePowerOn)
{
    effect = registry.create(typeId);
    if (const auto* descriptor = registry.find(typeId))
        title = descriptor->name;
    else
        title = typeId.fromLastOccurrenceOf(".", false, false);

    power.setTooltip("Switch " + title + " on or off (off passes the audio through untouched).");
    power.setWantsKeyboardFocus(false);
    power.onClick = [this] { edit.setDeviceEnabled(target, slotId, !enabled); };
    addAndMakeVisible(power);

    removeButton.setButtonText(juce::String::fromUTF8("\xc3\x97")); // multiplication sign
    removeButton.setTooltip("Remove " + title + " from the chain (undo brings it back).");
    removeButton.setWantsKeyboardFocus(false);
    removeButton.onClick = [this] { edit.removeDevice(target, slotId); };
    addAndMakeVisible(removeButton);

    int controlsWidth = 0;
    if (effect != nullptr)
    {
        for (auto& parameter : effect->parameters())
        {
            auto control = std::make_unique<ParameterControl>(parameter);
            control->onGestureStart = [this] { edit.beginGesture("Change " + title); };
            control->onGestureEnd = [this] { edit.endGesture(); };
            control->onChange = [this] { storeState(); };
            controlsWidth += control->getPreferredWidth();
            addAndMakeVisible(*control);
            controls.push_back(std::move(control));
        }
        if (dynamic_cast<dsp::ParametricEqEffect*>(effect.get()) != nullptr)
        {
            // GEdit's own EQ: an editable graph.
            eqEditor = std::make_unique<EqEditor>(*effect);
            eqEditor->setCompact(true);
            eqEditor->onGestureStart = [this] { edit.beginGesture("Change " + title); };
            eqEditor->onGestureEnd = [this] { edit.endGesture(); };
            eqEditor->onChange = [this]
            {
                for (auto& control : controls)
                    control->refresh();
                storeState();
            };
            addAndMakeVisible(*eqEditor);
        }
        else if (engine::mastering::countEqBands(*effect) > 0)
        {
            eqCurve = std::make_unique<EqCurve>(*effect);
            addAndMakeVisible(*eqCurve);
        }
    }

    // Two rows of controls; an EQ is wider for its curve.
    const auto wanted = (controlsWidth + 1) / 2 + 2 * theme::deviceCardPadding;
    preferredWidth =
        juce::jlimit(theme::deviceCardMinWidth, theme::deviceCardMaxWidth,
                     eqCurve != nullptr || eqEditor != nullptr ? juce::jmax(wanted, theme::deviceEqCardWidth) : wanted);
    setSlot(slot);
}

DeviceCard::~DeviceCard() = default;

void DeviceCard::setSlot(const model::EffectSlot& slot)
{
    dragging = false;
    enabled = slot.enabled;
    power.setToggleState(enabled, juce::dontSendNotification);
    if (effect != nullptr)
    {
        engine::DeviceChain::applyState(*effect, slot.state);
        for (auto& control : controls)
            control->refresh();
    }
    if (eqCurve != nullptr)
    {
        eqCurve->enabled = enabled;
        eqCurve->update();
    }
    if (eqEditor != nullptr)
    {
        eqEditor->setDeviceEnabled(enabled);
        eqEditor->refresh();
    }
    repaint();
}

void DeviceCard::storeState()
{
    if (effect == nullptr)
        return;
    if (eqCurve != nullptr)
        eqCurve->update();
    if (eqEditor != nullptr)
        eqEditor->refresh();
    edit.setDeviceState(target, slotId, effect->getState());
}

juce::Rectangle<int> DeviceCard::getTitleArea() const
{
    return getLocalBounds().removeFromTop(theme::deviceCardTitleHeight);
}

void DeviceCard::resized()
{
    auto bar = getTitleArea().reduced(3, 2);
    power.setBounds(bar.removeFromLeft(bar.getHeight()));
    removeButton.setBounds(bar.removeFromRight(bar.getHeight()));

    auto body = getLocalBounds().withTrimmedTop(theme::deviceCardTitleHeight).reduced(theme::deviceCardPadding);
    if (eqCurve != nullptr)
    {
        eqCurve->setBounds(body.removeFromTop(theme::deviceEqCurveHeight));
        body.removeFromTop(theme::deviceCardPadding);
    }
    if (eqEditor != nullptr)
    {
        eqEditor->setBounds(body.removeFromTop(theme::deviceEqCurveHeight));
        body.removeFromTop(theme::deviceCardPadding);
    }
    layoutControls(body);
}

void DeviceCard::layoutControls(juce::Rectangle<int> area)
{
    // Left to right, wrapping into rows.
    int x = area.getX(), y = area.getY(), rowHeight = 0;
    for (auto& control : controls)
    {
        const auto w = juce::jmin(area.getWidth(), control->getPreferredWidth());
        const auto h = control->getPreferredHeight();
        if (x + w > area.getRight() && x > area.getX())
        {
            x = area.getX();
            y += rowHeight + 2;
            rowHeight = 0;
        }
        control->setBounds(x, y, w, h);
        control->setVisible(y + h <= area.getBottom() + 2);
        x += w;
        rowHeight = juce::jmax(rowHeight, h);
    }
}

void DeviceCard::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(enabled ? theme::deviceCard : theme::deviceCardOff);
    g.fillRoundedRectangle(bounds, theme::cornerRadius * 2.0f);

    auto titleArea = getTitleArea();
    g.setColour(theme::deviceCardTitle);
    g.fillRoundedRectangle(titleArea.toFloat(), theme::cornerRadius * 2.0f);
    g.fillRect(titleArea.removeFromBottom(3)); // square off the bottom corners

    g.setColour(enabled ? theme::text : theme::textDim);
    g.setFont(theme::font(theme::deviceTitleFontHeight, true));
    g.drawText(title, getTitleArea().reduced(theme::deviceCardTitleHeight + 4, 0), juce::Justification::centredLeft,
               true);

    if (effect == nullptr)
    {
        g.setColour(theme::deviceUnavailable);
        g.setFont(theme::font(theme::deviceLabelFontHeight));
        g.drawFittedText("This device isn't available in this build. Its settings are kept.",
                         getLocalBounds().withTrimmedTop(theme::deviceCardTitleHeight).reduced(10),
                         juce::Justification::centred, 3);
    }

    g.setColour(dragging ? theme::deviceCardSelected : theme::deviceCardOutline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), theme::cornerRadius * 2.0f, 1.0f);
}

void DeviceCard::mouseDown(const juce::MouseEvent&) { dragging = false; }

void DeviceCard::mouseUp(const juce::MouseEvent&)
{
    dragging = false;
    repaint();
}

void DeviceCard::mouseDrag(const juce::MouseEvent& e)
{
    // Drag the title bar to move the device along the chain.
    if (dragging || !getTitleArea().contains(e.getMouseDownPosition()) || e.getDistanceFromDragStart() < 4)
        return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
    {
        dragging = true;
        repaint();
        container->startDragging(dragDescriptionFor(slotId), this);
    }
}

} // namespace gedit::ui
