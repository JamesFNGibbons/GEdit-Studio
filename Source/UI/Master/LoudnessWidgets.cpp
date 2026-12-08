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

#include "UI/Master/LoudnessWidgets.h"

#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace gedit::ui
{

namespace loudness
{
bool hasReading(float lufs) noexcept { return std::isfinite(lufs) && lufs > engine::MasterBus::silentLufs; }

juce::String formatLufs(float lufs)
{
    if (!hasReading(lufs))
        return juce::String::fromUTF8("\xe2\x80\x94"); // em dash
    const auto text = juce::String(std::abs(lufs), 1);
    return lufs < -0.05f ? juce::String::fromUTF8("\xe2\x88\x92") + text : text;
}

juce::Colour colourFor(float value, float targetValue, bool isCeiling)
{
    if (!hasReading(value))
        return theme::loudnessUnit;
    if (isCeiling)
        return value > targetValue + 0.05f ? theme::loudnessOffTarget : theme::loudnessOnTarget;
    const auto off = std::abs(value - targetValue);
    return off <= 1.0f ? theme::loudnessOnTarget : off <= 3.0f ? theme::loudnessNearTarget : theme::loudnessValue;
}
} // namespace loudness

// =============================================================================================
LoudnessReadout::LoudnessReadout(engine::AudioEngine& e, Layout l) : engine(e), layout(l)
{
    setTooltip("Master loudness (EBU R128) after the master devices: Integrated over the whole playback, "
               "Short-term (3 s), Momentary (400 ms), True Peak and Loudness Range. Click to start measuring "
               "again.");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void LoudnessReadout::setTarget(std::optional<engine::MasteringTarget> t)
{
    target = t;
    repaint();
}

void LoudnessReadout::mouseUp(const juce::MouseEvent& e)
{
    if (e.mouseWasClicked())
        engine.resetMasterMeters();
}

void LoudnessReadout::visibilityChanged() { updateTimer(); }
void LoudnessReadout::parentHierarchyChanged() { updateTimer(); }

void LoudnessReadout::updateTimer()
{
    if (isShowing())
        startTimerHz(theme::loudnessRefreshHz);
    else
        stopTimer();
}

void LoudnessReadout::timerCallback()
{
    meters = engine.getMasterMeters();
    repaint();
}

void LoudnessReadout::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(theme::loudnessBed);
    g.fillRoundedRectangle(bounds.toFloat(), theme::cornerRadius);

    const auto& m = meters.mastered;
    const auto lufsTarget = target ? target->lufs : 0.0f;
    const auto peakTarget = target ? target->truePeakDb : 0.0f;
    const auto lufsColour = [&](float v)
    { return target ? loudness::colourFor(v, lufsTarget, false) : theme::loudnessValue; };
    const auto peakColour = target ? loudness::colourFor(m.truePeakDb, peakTarget, true)
                                   : (m.truePeakDb > 0.0f ? theme::loudnessOffTarget : theme::loudnessValue);

    if (layout == Layout::compact)
    {
        // "-14.2 LUFS  -1.0 TP" in one row.
        auto area = bounds.reduced(6, 0);
        const auto half = area.getWidth() * 3 / 5;
        auto left = area.removeFromLeft(half);
        g.setFont(theme::monoFont(theme::loudnessSmallFontHeight));
        g.setColour(lufsColour(m.integratedLufs));
        g.drawText(loudness::formatLufs(m.integratedLufs), left.removeFromLeft(left.getWidth() - 28),
                   juce::Justification::centredRight, false);
        g.setColour(theme::loudnessUnit);
        g.setFont(theme::font(theme::loudnessLabelFontHeight));
        g.drawText("LUFS", left, juce::Justification::centredRight, false);

        g.setFont(theme::monoFont(theme::loudnessSmallFontHeight));
        g.setColour(peakColour);
        g.drawText(loudness::formatLufs(m.truePeakDb), area.removeFromLeft(area.getWidth() - 18),
                   juce::Justification::centredRight, false);
        g.setColour(theme::loudnessUnit);
        g.setFont(theme::font(theme::loudnessLabelFontHeight));
        g.drawText("TP", area, juce::Justification::centredRight, false);
        return;
    }

    // Stacked: label over value, one row each.
    struct Row
    {
        const char* label;
        float value;
        const char* unit;
        juce::Colour colour;
    };
    const Row rows[] = {
        {"INTEGRATED", m.integratedLufs, "LUFS", lufsColour(m.integratedLufs)},
        {"SHORT-TERM", m.shortTermLufs, "LUFS", lufsColour(m.shortTermLufs)},
        {"MOMENTARY", m.momentaryLufs, "LUFS", theme::loudnessValue},
        {"TRUE PEAK", m.truePeakDb, "dBTP", peakColour},
        {"RANGE", m.loudnessRange, "LU", theme::loudnessValue},
    };

    auto area = bounds.reduced(8, 6);
    const auto rowHeight = area.getHeight() / static_cast<int>(std::size(rows));
    for (const auto& row : rows)
    {
        auto r = area.removeFromTop(rowHeight);
        g.setColour(theme::loudnessUnit);
        g.setFont(theme::font(theme::loudnessLabelFontHeight, true).withExtraKerningFactor(0.08f));
        g.drawText(row.label, r.removeFromTop(12), juce::Justification::centredLeft, false);

        const auto isRange = juce::String(row.unit) == "LU";
        const auto text = isRange
                              ? (std::isfinite(row.value) && row.value > 0.0f ? juce::String(row.value, 1)
                                                                              : juce::String::fromUTF8("\xe2\x80\x94"))
                              : loudness::formatLufs(row.value);
        g.setColour(row.colour);
        g.setFont(theme::monoFont(theme::loudnessMediumFontHeight));
        g.drawText(text, r.removeFromLeft(r.getWidth() - 34), juce::Justification::centredLeft, false);
        g.setColour(theme::loudnessUnit);
        g.setFont(theme::font(theme::loudnessLabelFontHeight));
        g.drawText(row.unit, r, juce::Justification::centredLeft, false);
    }
}

// =============================================================================================
LoudnessHistory::LoudnessHistory()
{
    const auto size = static_cast<size_t>(theme::loudnessHistorySeconds * theme::loudnessHistoryRateHz);
    mastered.assign(size, -100.0f);
    original.assign(size, -100.0f);
    setTooltip("Short-term loudness over the last two minutes of playback: the mastered mix (filled) and the "
               "original (faint line). The dashed line is the target.");
}

void LoudnessHistory::push(float masteredLufs, float originalLufs)
{
    mastered[head] = masteredLufs;
    original[head] = originalLufs;
    head = (head + 1) % mastered.size();
    count = juce::jmin(count + 1, mastered.size());
    rebuildPaths();
    repaint();
}

void LoudnessHistory::clear()
{
    std::fill(mastered.begin(), mastered.end(), -100.0f);
    std::fill(original.begin(), original.end(), -100.0f);
    head = count = 0;
    rebuildPaths();
    repaint();
}

void LoudnessHistory::setTargetLufs(std::optional<float> lufs)
{
    targetLufs = lufs;
    repaint();
}

void LoudnessHistory::resized() { rebuildPaths(); }

float LoudnessHistory::yFor(float lufs) const noexcept
{
    const auto clamped = juce::jlimit(theme::loudnessScaleBottomLufs, theme::loudnessScaleTopLufs,
                                      std::isfinite(lufs) ? lufs : theme::loudnessScaleBottomLufs);
    const auto proportion =
        (theme::loudnessScaleTopLufs - clamped) / (theme::loudnessScaleTopLufs - theme::loudnessScaleBottomLufs);
    return proportion * static_cast<float>(getHeight());
}

void LoudnessHistory::rebuildPaths()
{
    masteredPath.clear();
    masteredFill.clear();
    originalPath.clear();
    if (count < 2 || getWidth() <= 0)
        return;

    const auto size = mastered.size();
    const auto step = static_cast<float>(getWidth()) / static_cast<float>(size - 1);
    const auto bottom = static_cast<float>(getHeight());
    const auto first = size - count; // oldest stored point, counted from the left edge
    for (size_t i = 0; i < count; ++i)
    {
        const auto index = (head + size - count + i) % size;
        const auto x = static_cast<float>(first + i) * step;
        const auto ym = yFor(mastered[index]);
        const auto yo = yFor(original[index]);
        if (i == 0)
        {
            masteredPath.startNewSubPath(x, ym);
            masteredFill.startNewSubPath(x, bottom);
            masteredFill.lineTo(x, ym);
            originalPath.startNewSubPath(x, yo);
        }
        else
        {
            masteredPath.lineTo(x, ym);
            masteredFill.lineTo(x, ym);
            originalPath.lineTo(x, yo);
        }
    }
    masteredFill.lineTo(static_cast<float>(getWidth()), bottom);
    masteredFill.closeSubPath();
}

void LoudnessHistory::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::loudnessBed);
    g.fillRoundedRectangle(bounds, theme::cornerRadius);

    // Grid every 6 LU, labelled.
    g.setFont(theme::font(theme::loudnessLabelFontHeight));
    for (auto lufs = theme::loudnessScaleTopLufs - 6.0f; lufs > theme::loudnessScaleBottomLufs; lufs -= 6.0f)
    {
        const auto y = yFor(lufs);
        g.setColour(theme::eqCurveGrid);
        g.drawHorizontalLine(juce::roundToInt(y), 0.0f, bounds.getWidth());
        g.setColour(theme::loudnessUnit.withAlpha(0.6f));
        g.drawText(juce::String(juce::roundToInt(lufs)), juce::Rectangle<float>(4.0f, y - 12.0f, 30.0f, 11.0f),
                   juce::Justification::centredLeft, false);
    }

    g.setColour(theme::loudnessHistoryFill);
    g.fillPath(masteredFill);
    g.setColour(theme::loudnessHistoryOriginal);
    g.strokePath(originalPath, juce::PathStrokeType(1.0f));
    g.setColour(theme::loudnessHistoryLine);
    g.strokePath(masteredPath, juce::PathStrokeType(1.5f));

    if (targetLufs)
    {
        const auto y = yFor(*targetLufs);
        g.setColour(theme::loudnessTarget);
        const float dashes[] = {5.0f, 4.0f};
        g.drawDashedLine(juce::Line<float>(0.0f, y, bounds.getWidth(), y), dashes, 2, 1.2f);
        g.setFont(theme::font(theme::loudnessLabelFontHeight, true));
        g.drawText("TARGET " + loudness::formatLufs(*targetLufs),
                   juce::Rectangle<float>(bounds.getWidth() - 110.0f, y - 13.0f, 104.0f, 12.0f),
                   juce::Justification::centredRight, false);
    }
}

// =============================================================================================
GainReductionMeter::GainReductionMeter()
{
    setTooltip("Gain reduction: how much the master devices (compressor, multiband, limiter) are turning the "
               "mix down right now.");
}

void GainReductionMeter::setReduction(float db)
{
    const auto reduction = juce::jmin(0.0f, std::isfinite(db) ? db : 0.0f);
    // Instant attack, slow release, so short reductions stay readable.
    const auto next = reduction < shownDb ? reduction : shownDb + (reduction - shownDb) * 0.15f;
    if (std::abs(next - shownDb) > 0.01f)
    {
        shownDb = next;
        repaint();
    }
}

void GainReductionMeter::paint(juce::Graphics& g)
{
    constexpr float rangeDb = 12.0f;
    auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::loudnessBed);
    g.fillRoundedRectangle(bounds, theme::cornerRadius);

    auto label = bounds.removeFromBottom(14.0f);
    g.setColour(theme::loudnessUnit);
    g.setFont(theme::font(theme::loudnessLabelFontHeight, true));
    g.drawText("GR", label, juce::Justification::centred, false);

    auto bar = bounds.reduced(6.0f, 4.0f);
    const auto proportion = juce::jlimit(0.0f, 1.0f, -shownDb / rangeDb);
    g.setColour(theme::gainReduction);
    g.fillRect(bar.withHeight(bar.getHeight() * proportion));

    g.setColour(theme::loudnessUnit.withAlpha(0.5f));
    for (int db = 3; db < static_cast<int>(rangeDb); db += 3)
    {
        const auto y = bar.getY() + bar.getHeight() * static_cast<float>(db) / rangeDb;
        g.drawHorizontalLine(juce::roundToInt(y), bar.getX(), bar.getRight());
    }
}

} // namespace gedit::ui
