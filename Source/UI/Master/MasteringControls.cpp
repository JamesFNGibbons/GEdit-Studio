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

#include "UI/Master/MasteringControls.h"

#include "DSP/Analysis/SpectrumAnalyser.h"
#include "DSP/Framework/EffectRegistry.h"
#include "Engine/AudioEngine.h"
#include "Engine/DeviceChain.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "UI/Devices/ParameterControl.h"
#include "UI/Master/EqEditor.h"
#include "UI/Master/MasterKnob.h"
#include "UI/Theme.h"
#include "UI/Widgets/ToggleTextButton.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr int numBandGroups = 3; // the multiband's Low, Mid and High columns
constexpr int bandColumnHeaderHeight = 16;
constexpr int limiterReadoutWidth = 84; // the limiter's big gain-reduction number
constexpr int bandKnobWidth = 46;       // a knob in one of the multiband's columns
constexpr float meterRangeDb = 12.0f;   // a header meter's full scale
constexpr float meterRepaintThresholdDb = 0.05f;
constexpr double maxFrameGapMs = 250.0;

const char* const bandGroupNames[numBandGroups] = {"Low", "Mid", "High"};

juce::Colour bandGroupColour(int group)
{
    switch (group)
    {
        case 1: return theme::multibandLow;
        case 2: return theme::multibandMid;
        default: return theme::multibandHigh;
    }
}

juce::String formatReduction(float db)
{
    if (db > -0.05f)
        return "0.0 dB";
    return juce::String::fromUTF8("\xe2\x88\x92") + juce::String(-db, 1) + " dB";
}

bool showsGainReduction(const juce::String& typeId)
{
    return typeId == engine::mastering::compressorId || typeId == engine::mastering::multibandId ||
           typeId == engine::mastering::limiterId;
}
} // namespace

// =================================================================================================
/** One device's section: header (power, name, meter, Add) over its controls. */
class MasteringControls::Section : public juce::Component
{
public:
    Section(MasteringControls& o, const juce::String& type)
        : owner(o),
          typeId(type),
          power("", theme::devicePowerOn),
          tiltButton("Tilt", theme::accent)
    {
        const auto& registry = dsp::EffectRegistry::instance();
        effect = registry.create(typeId);
        if (const auto* descriptor = registry.find(typeId))
            title = descriptor->name;
        else
            title = typeId.fromLastOccurrenceOf(".", false, false);

        power.setTooltip("Switch " + title + " on or off (off passes the audio through untouched).");
        power.setWantsKeyboardFocus(false);
        power.setClickingTogglesState(false);
        power.onClick = [this]
        {
            if (present)
                owner.edit.setDeviceEnabled(model::ChainTarget::master(), slotId, !enabled);
        };
        addAndMakeVisible(power);

        addButton.setTooltip("Add " + title + " to the master chain, in mastering order.");
        addButton.setWantsKeyboardFocus(false);
        addButton.onClick = [this]
        {
            const auto* chain = owner.edit.getChain(model::ChainTarget::master());
            const auto index = chain != nullptr ? insertIndexFor(*chain, typeId) : 0;
            owner.edit.addDevice(model::ChainTarget::master(), typeId, {}, index);
        };
        addChildComponent(addButton);

        if (effect == nullptr)
            return;

        if (typeId == engine::mastering::eqId)
        {
            eqEditor = std::make_unique<EqEditor>(*effect);
            eqEditor->onGestureStart = [this] { beginGesture(); };
            eqEditor->onGestureEnd = [this] { endGesture(); };
            eqEditor->onChange = [this] { store(); };
            addAndMakeVisible(*eqEditor);

            tiltButton.setTooltip("Tilt the analyser by 4.5 dB per octave (pivoting at 1 kHz) so a typical mix "
                                  "looks flat, like Pro-Q's default.");
            tiltButton.setWantsKeyboardFocus(false);
            tiltButton.setClickingTogglesState(false);
            tiltButton.setToggleState(true, juce::dontSendNotification);
            tiltButton.onClick = [this]
            {
                const auto on = !tiltButton.getToggleState();
                tiltButton.setToggleState(on, juce::dontSendNotification);
                owner.setTilt(on);
            };
            addAndMakeVisible(tiltButton);
        }

        for (const auto& spec : controlsFor(typeId))
        {
            auto* parameter = effect->parameters().find(spec.parameterId);
            if (parameter == nullptr)
            {
                jassertfalse; // the table and the effect disagree; see the tests
                continue;
            }
            if (spec.kind == ControlKind::knob)
            {
                auto knob = std::make_unique<MasterKnob>(*parameter, spec.label);
                if (spec.group > 0)
                    knob->setArcColour(bandGroupColour(spec.group));
                knob->onGestureStart = [this] { beginGesture(); };
                knob->onGestureEnd = [this] { endGesture(); };
                knob->onChange = [this] { store(); };
                addAndMakeVisible(*knob);
                knobs.push_back({std::move(knob), spec.group});
            }
            else
            {
                auto control = std::make_unique<ParameterControl>(*parameter);
                control->onGestureStart = [this] { beginGesture(); };
                control->onGestureEnd = [this] { endGesture(); };
                control->onChange = [this] { store(); };
                addAndMakeVisible(*control);
                others.push_back({std::move(control), spec.group, spec.kind});
            }
        }
    }

    const juce::String& getTypeId() const noexcept { return typeId; }
    EqEditor* getEqEditor() const noexcept { return eqEditor.get(); }
    int getSlotIndex() const noexcept { return present ? slotIndex : -1; }

    /** Show `slot` (the chain's first device of this type, at `index`), or the missing state. */
    void setSlot(const model::EffectSlot* slot, int index)
    {
        const auto wasPresent = present;
        present = slot != nullptr && effect != nullptr;
        slotIndex = index;
        if (slot != nullptr)
        {
            slotId = slot->id;
            enabled = slot->enabled;
        }
        else
        {
            slotId = juce::Uuid::null();
            enabled = true;
        }

        if (effect != nullptr)
        {
            // A missing device shows its defaults.
            engine::DeviceChain::applyState(*effect, slot != nullptr ? slot->state : juce::ValueTree());
            for (auto& knob : knobs)
                knob.control->refresh();
            for (auto& other : others)
                other.control->refresh();
            if (eqEditor != nullptr)
            {
                eqEditor->setDeviceEnabled(enabled);
                eqEditor->refresh();
            }
        }

        power.setToggleState(present && enabled, juce::dontSendNotification);
        power.setVisible(present);
        addButton.setVisible(!present);
        addButton.setEnabled(effect != nullptr);
        for (auto& knob : knobs)
            knob.control->setEnabled(present);
        for (auto& other : others)
            other.control->setEnabled(present);
        if (eqEditor != nullptr)
            eqEditor->setEnabled(present);
        if (!present)
            setGainReduction(0.0f);
        if (wasPresent != present)
            resized();
        repaint();
    }

    void setGainReduction(float db)
    {
        db = juce::jmin(0.0f, db);
        if (std::abs(db - gainReductionDb) < meterRepaintThresholdDb)
            return;
        gainReductionDb = db;
        gainReductionText = formatReduction(db);
        repaint(getHeaderArea());
        if (typeId == engine::mastering::limiterId)
            repaint(limiterReadoutArea);
    }

    /** The height the section needs at `width`. */
    int getPreferredHeight(int width)
    {
        return theme::masterControlsHeaderHeight + layoutBody(getBodyArea(width), false) + theme::masterControlsPadding;
    }

    void resized() override
    {
        auto header = getHeaderArea().reduced(theme::masterControlsPadding / 2, 3);
        power.setBounds(header.removeFromLeft(header.getHeight()));
        addButton.setBounds(header.removeFromRight(theme::masterControlsAddButtonWidth));
        if (eqEditor != nullptr)
            tiltButton.setBounds(header.removeFromRight(40));
        layoutBody(getBodyArea(getWidth()), true);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(present ? theme::masterControlsBackground : theme::masterControlsMissing);
        g.fillRoundedRectangle(bounds, theme::cornerRadius * 2.0f);

        auto header = getHeaderArea();
        g.setColour(theme::masterControlsHeader.withMultipliedAlpha(present ? 1.0f : 0.6f));
        g.fillRoundedRectangle(header.toFloat(), theme::cornerRadius * 2.0f);
        g.fillRect(header.removeFromBottom(3));

        auto titleArea = getHeaderArea().reduced(theme::masterControlsPadding / 2, 0);
        titleArea.removeFromLeft(theme::masterControlsHeaderHeight);
        g.setColour(present && enabled ? theme::text : theme::textDim);
        g.setFont(theme::font(theme::masterControlsTitleFontHeight, true));
        g.drawText(title, titleArea, juce::Justification::centredLeft, true);

        if (!present)
        {
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::masterKnobLabelFontHeight));
            g.drawText(effect != nullptr ? "Not in the master chain" : "Not available in this build",
                       titleArea.withTrimmedRight(theme::masterControlsAddButtonWidth + 6),
                       juce::Justification::centredRight, true);
        }
        else if (showsGainReduction(typeId))
        {
            paintMeter(g);
        }

        // The multiband's column headings.
        for (size_t i = 0; i < bandColumns.size(); ++i)
        {
            if (bandColumns[i].isEmpty())
                continue;
            const auto group = static_cast<int>(i) + 1;
            auto heading = bandColumns[i].withHeight(bandColumnHeaderHeight);
            g.setColour(bandGroupColour(group).withMultipliedAlpha(present ? 1.0f : 0.4f));
            g.fillRect(heading.removeFromBottom(2).reduced(4, 0));
            g.setFont(theme::font(theme::masterKnobLabelFontHeight, true));
            g.drawText(bandGroupNames[group - 1], heading, juce::Justification::centred, false);
        }

        if (!limiterReadoutArea.isEmpty())
        {
            auto area = limiterReadoutArea;
            g.setColour(theme::loudnessBed);
            g.fillRoundedRectangle(area.toFloat(), theme::cornerRadius * 2.0f);
            g.setColour(theme::loudnessUnit);
            g.setFont(theme::font(theme::masterKnobLabelFontHeight));
            g.drawText("GAIN REDUCTION", area.removeFromTop(16), juce::Justification::centred, false);
            g.setColour(gainReductionDb < -0.05f ? theme::gainReduction : theme::loudnessValue);
            g.setFont(theme::monoFont(theme::masterLimiterGrFontHeight));
            g.drawFittedText(present ? gainReductionText : juce::String::fromUTF8("\xe2\x80\x94"), area,
                             juce::Justification::centred, 1, 0.7f);
        }

        g.setColour(theme::masterControlsOutline);
        g.drawRoundedRectangle(bounds.reduced(0.5f), theme::cornerRadius * 2.0f, 1.0f);
    }

private:
    struct KnobItem
    {
        std::unique_ptr<MasterKnob> control;
        int group = 0;
    };
    struct OtherItem
    {
        std::unique_ptr<ParameterControl> control;
        int group = 0;
        ControlKind kind = ControlKind::toggle;
    };

    juce::Rectangle<int> getHeaderArea() const
    {
        return getLocalBounds().removeFromTop(theme::masterControlsHeaderHeight);
    }

    juce::Rectangle<int> getBodyArea(int width) const
    {
        return juce::Rectangle<int>(0, theme::masterControlsHeaderHeight, width, 10000)
            .reduced(theme::masterControlsPadding, 0)
            .withTrimmedTop(theme::masterControlsGap);
    }

    juce::Rectangle<int> getMeterArea() const
    {
        auto header = getHeaderArea().reduced(theme::masterControlsPadding / 2, 7);
        header.removeFromRight(theme::masterControlsAddButtonWidth + 4);
        return header.removeFromRight(theme::masterControlsGrMeterWidth);
    }

    void paintMeter(juce::Graphics& g) const
    {
        const auto area = getMeterArea().toFloat();
        g.setColour(theme::loudnessBed);
        g.fillRoundedRectangle(area, 2.0f);
        const auto amount = juce::jlimit(0.0f, 1.0f, -gainReductionDb / meterRangeDb);
        if (amount > 0.0f)
        {
            g.setColour(theme::gainReduction);
            g.fillRoundedRectangle(area.withTrimmedLeft(area.getWidth() * (1.0f - amount)), 2.0f);
        }
        g.setColour(theme::textDim);
        g.setFont(theme::monoFont(theme::masterKnobLabelFontHeight));
        g.drawText(gainReductionText, area.withX(area.getX() - 52.0f).withWidth(48.0f),
                   juce::Justification::centredRight, false);
    }

    /** Lays out (when `apply`) or measures the body: the EQ graph, then group 0's choices, knobs and
        toggles, then the multiband's three columns. Returns the height used. */
    int layoutBody(juce::Rectangle<int> area, bool apply)
    {
        const auto top = area.getY();
        if (apply)
        {
            limiterReadoutArea = {};
            bandColumns.fill({});
        }

        if (eqEditor != nullptr)
        {
            const auto graph = area.removeFromTop(theme::eqEditorHeight);
            if (apply)
                eqEditor->setBounds(graph);
            area.removeFromTop(theme::masterControlsGap);
        }

        auto main = area;
        if (typeId == engine::mastering::limiterId)
        {
            auto readout = main.removeFromRight(limiterReadoutWidth);
            main.removeFromRight(theme::masterControlsGap);
            readout.setHeight(MasterKnob::getPreferredHeight());
            if (apply)
                limiterReadoutArea = readout;
        }
        const auto mainHeight = layoutGroup(main, 0, apply);
        area.removeFromTop(mainHeight);

        bool hasBands = false;
        for (const auto& knob : knobs)
            hasBands = hasBands || knob.group > 0;
        if (hasBands)
        {
            area.removeFromTop(theme::masterControlsGap);
            const auto columnWidth = (area.getWidth() - 2 * theme::masterControlsGap) / numBandGroups;
            int tallest = 0;
            for (int group = 1; group <= numBandGroups; ++group)
            {
                auto column = area.withWidth(columnWidth)
                                  .withX(area.getX() + (group - 1) * (columnWidth + theme::masterControlsGap));
                auto inner = column.withTrimmedTop(bandColumnHeaderHeight + 2);
                const auto used = bandColumnHeaderHeight + 2 + layoutGroup(inner, group, apply);
                tallest = juce::jmax(tallest, used);
                if (apply)
                    bandColumns[static_cast<size_t>(group - 1)] = column.withHeight(used);
            }
            area.removeFromTop(tallest);
        }
        return area.getY() - top;
    }

    /** One group: its choices (full width), its knobs (wrapping rows) and its toggles (one row). */
    int layoutGroup(juce::Rectangle<int> area, int group, bool apply)
    {
        const auto top = area.getY();
        for (auto& other : others)
            if (other.group == group && other.kind == ControlKind::choice)
            {
                const auto row = area.removeFromTop(other.control->getPreferredHeight());
                if (apply)
                    other.control->setBounds(row);
                area.removeFromTop(2);
            }

        int count = 0;
        for (const auto& knob : knobs)
            count += knob.group == group ? 1 : 0;
        if (count > 0)
        {
            // The multiband's narrow columns pack their knobs a little tighter.
            const auto cellMinimum = group > 0 ? bandKnobWidth : MasterKnob::getPreferredWidth();
            const auto perRow = juce::jlimit(1, count, area.getWidth() / cellMinimum);
            const auto rows = (count + perRow - 1) / perRow;
            const auto cellWidth = area.getWidth() / perRow;
            int i = 0;
            for (auto& knob : knobs)
            {
                if (knob.group != group)
                    continue;
                const auto row = i / perRow, column = i % perRow;
                // Centre a short last row.
                const auto inRow = row == rows - 1 ? count - row * perRow : perRow;
                const auto offset = (perRow - inRow) * cellWidth / 2;
                if (apply)
                    knob.control->setBounds(area.getX() + offset + column * cellWidth,
                                            area.getY() + row * MasterKnob::getPreferredHeight(), cellWidth,
                                            MasterKnob::getPreferredHeight());
                ++i;
            }
            area.removeFromTop(rows * MasterKnob::getPreferredHeight());
        }

        int toggles = 0;
        for (const auto& other : others)
            toggles += other.group == group && other.kind == ControlKind::toggle ? 1 : 0;
        if (toggles > 0)
        {
            area.removeFromTop(2);
            auto row = area.removeFromTop(theme::masterControlsToggleHeight + 4);
            const auto width = juce::jmin(row.getWidth() / toggles, 110);
            row = row.withSizeKeepingCentre(width * toggles, row.getHeight());
            for (auto& other : others)
                if (other.group == group && other.kind == ControlKind::toggle && apply)
                    other.control->setBounds(row.removeFromLeft(width).reduced(2, 0));
        }
        return area.getY() - top;
    }

    void beginGesture() { owner.edit.beginGesture("Change " + title); }
    void endGesture() { owner.edit.endGesture(); }

    void store()
    {
        if (!present || effect == nullptr)
            return;
        owner.edit.setDeviceState(model::ChainTarget::master(), slotId, effect->getState());
    }

    MasteringControls& owner;
    const juce::String typeId;
    juce::String title;
    std::unique_ptr<dsp::Effect> effect; // the section's own copy, never processed
    std::unique_ptr<EqEditor> eqEditor;
    std::vector<KnobItem> knobs;
    std::vector<OtherItem> others;
    ToggleTextButton power, tiltButton;
    juce::TextButton addButton{"Add"};

    juce::Uuid slotId;
    int slotIndex = -1;
    bool present = false, enabled = true;
    float gainReductionDb = 0.0f;
    juce::String gainReductionText = "0.0 dB";
    juce::Rectangle<int> limiterReadoutArea;
    std::array<juce::Rectangle<int>, numBandGroups> bandColumns{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Section)
};

// =================================================================================================
const std::vector<juce::String>& MasteringControls::deviceOrder()
{
    namespace m = engine::mastering;
    static const std::vector<juce::String> order{m::eqId,    m::compressorId, m::multibandId,
                                                 m::widthId, m::saturationId, m::limiterId};
    return order;
}

std::vector<MasteringControls::ControlSpec> MasteringControls::controlsFor(const juce::String& typeId)
{
    namespace m = engine::mastering;
    using K = ControlKind;
    if (typeId == m::eqId)
        return {{"output", "Output", K::knob, 0}};
    if (typeId == m::compressorId)
        return {{"threshold", "Threshold", K::knob, 0}, {"ratio", "Ratio", K::knob, 0},
                {"attack", "Attack", K::knob, 0},       {"release", "Release", K::knob, 0},
                {"makeup", "Makeup", K::knob, 0},       {"mix", "Mix", K::knob, 0},
                {"knee", "Knee", K::knob, 0},           {"auto_release", "Auto Release", K::toggle, 0}};
    if (typeId == m::multibandId)
        return {{"xover_low", "Low / Mid", K::knob, 0},
                {"xover_high", "Mid / High", K::knob, 0},
                {"knee", "Knee", K::knob, 0},
                {"output", "Output", K::knob, 0},
                {"low_threshold", "Threshold", K::knob, 1},
                {"low_ratio", "Ratio", K::knob, 1},
                {"low_makeup", "Makeup", K::knob, 1},
                {"low_solo", "Solo", K::toggle, 1},
                {"low_bypass", "Bypass", K::toggle, 1},
                {"mid_threshold", "Threshold", K::knob, 2},
                {"mid_ratio", "Ratio", K::knob, 2},
                {"mid_makeup", "Makeup", K::knob, 2},
                {"mid_solo", "Solo", K::toggle, 2},
                {"mid_bypass", "Bypass", K::toggle, 2},
                {"high_threshold", "Threshold", K::knob, 3},
                {"high_ratio", "Ratio", K::knob, 3},
                {"high_makeup", "Makeup", K::knob, 3},
                {"high_solo", "Solo", K::toggle, 3},
                {"high_bypass", "Bypass", K::toggle, 3}};
    if (typeId == m::widthId)
        return {
            {"width", "Width", K::knob, 0}, {"bass_mono", "Bass Mono", K::knob, 0}, {"balance", "Balance", K::knob, 0}};
    if (typeId == m::saturationId)
        return {{"type", "Type", K::choice, 0},
                {"drive", "Drive", K::knob, 0},
                {"mix", "Mix", K::knob, 0},
                {"output", "Output", K::knob, 0}};
    if (typeId == m::limiterId)
        return {{"gain", "Gain", K::knob, 0},
                {"ceiling", "Ceiling", K::knob, 0},
                {"release", "Release", K::knob, 0},
                {"auto_release", "Auto Release", K::toggle, 0}};
    return {};
}

int MasteringControls::insertIndexFor(const model::EffectChainState& chain, const juce::String& typeId)
{
    const auto rankOf = [](const juce::String& type)
    {
        const auto& order = deviceOrder();
        const auto found = std::find(order.begin(), order.end(), type);
        return found == order.end() ? -1 : static_cast<int>(found - order.begin());
    };
    const auto rank = rankOf(typeId);
    if (rank < 0)
        return static_cast<int>(chain.slots.size());
    for (size_t i = 0; i < chain.slots.size(); ++i)
        if (rankOf(chain.slots[i].typeId) > rank)
            return static_cast<int>(i);
    return static_cast<int>(chain.slots.size());
}

// =================================================================================================
MasteringControls::MasteringControls(model::Edit& e, engine::AudioEngine& ae)
    : edit(e),
      engine(ae),
      preAnalyser(std::make_unique<dsp::analysis::SpectrumAnalyser>()),
      postAnalyser(std::make_unique<dsp::analysis::SpectrumAnalyser>()),
      tapBuffer(static_cast<size_t>(dsp::analysis::SpectrumAnalyser::fftSize), 0.0f)
{
    setTilt(true);

    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(6);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible(viewport);

    for (const auto& typeId : deviceOrder())
    {
        auto section = std::make_unique<Section>(*this, typeId);
        if (auto* eq = section->getEqEditor())
            eq->setSpectra(preAnalyser.get(), postAnalyser.get());
        content.addAndMakeVisible(*section);
        sections.push_back(std::move(section));
    }

    edit.addListener(this);
    updateFromChain();
}

MasteringControls::~MasteringControls()
{
    edit.removeListener(this);
    setActive(false);
    for (auto& section : sections)
        if (auto* eq = section->getEqEditor())
            eq->setSpectra(nullptr, nullptr);
}

void MasteringControls::setActive(bool shouldBeActive)
{
    if (active == shouldBeActive)
        return;
    active = shouldBeActive;
    engine.setMasterSpectrumTapEnabled(active);
    preAnalyser->reset();
    postAnalyser->reset();
    if (active)
    {
        lastFrameMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(theme::spectrumRefreshHz);
    }
    else
    {
        stopTimer();
        for (auto& section : sections)
        {
            section->setGainReduction(0.0f);
            if (auto* eq = section->getEqEditor())
                eq->spectrumUpdated();
        }
    }
}

void MasteringControls::setTilt(bool on)
{
    const auto tilt = on ? dsp::analysis::SpectrumAnalyser::musicTiltDbPerOctave : 0.0f;
    preAnalyser->setTilt(tilt);
    postAnalyser->setTilt(tilt);
}

void MasteringControls::editChanged() { updateFromChain(); }

void MasteringControls::updateFromChain()
{
    const auto* chain = edit.getChain(model::ChainTarget::master());
    for (auto& section : sections)
    {
        const model::EffectSlot* slot = nullptr;
        int index = -1;
        if (chain != nullptr)
            for (size_t i = 0; i < chain->slots.size(); ++i)
                if (chain->slots[i].typeId == section->getTypeId())
                {
                    slot = &chain->slots[i];
                    index = static_cast<int>(i);
                    break;
                }
        section->setSlot(slot, index);
    }
}

void MasteringControls::timerCallback()
{
    if (!isShowing())
        return;

    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto elapsedSeconds = juce::jlimit(0.0, maxFrameGapMs, now - lastFrameMs) / 1000.0;
    lastFrameMs = now;

    for (auto& section : sections)
        section->setGainReduction(engine.getMasterDeviceGainReductionDb(section->getSlotIndex()));

    // The analyser: only for a visible EQ section.
    EqEditor* eq = nullptr;
    for (auto& section : sections)
        if (section->getEqEditor() != nullptr && section->getSlotIndex() >= 0)
            eq = section->getEqEditor();
    if (eq == nullptr)
        return;

    const auto rate = engine.getMasterSampleRate();
    preAnalyser->setSampleRate(rate);
    postAnalyser->setSampleRate(rate);
    const auto size = dsp::analysis::SpectrumAnalyser::fftSize;
    if (engine.isPlaying())
    {
        // A torn read (the audio thread lapped the copy) just skips this frame for that tap.
        if (engine.readMasterSpectrum(engine::MasterBus::TapPoint::preChain, tapBuffer.data(), size))
            preAnalyser->process(tapBuffer.data(), elapsedSeconds);
        if (engine.readMasterSpectrum(engine::MasterBus::TapPoint::postChain, tapBuffer.data(), size))
            postAnalyser->process(tapBuffer.data(), elapsedSeconds);
    }
    else
    {
        preAnalyser->decay(elapsedSeconds);
        postAnalyser->decay(elapsedSeconds);
    }
    eq->spectrumUpdated();
}

void MasteringControls::resized()
{
    viewport.setBounds(getLocalBounds());
    layoutSections();
}

void MasteringControls::layoutSections()
{
    const auto width = juce::jmax(0, viewport.getWidth() - viewport.getScrollBarThickness() - 2);
    int y = 0;
    for (auto& section : sections)
    {
        const auto height = section->getPreferredHeight(width);
        section->setBounds(0, y, width, height);
        y += height + theme::masterControlsGap;
    }
    content.setSize(width, juce::jmax(0, y - theme::masterControlsGap));
}

void MasteringControls::paint(juce::Graphics&) {}

} // namespace gedit::ui
