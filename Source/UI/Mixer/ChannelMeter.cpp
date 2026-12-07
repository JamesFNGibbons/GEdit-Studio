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

#include "UI/Mixer/ChannelMeter.h"

#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr float barGap = 1.0f; // between the L and R bars
constexpr float tickLength = 3.0f;
constexpr float labelHeight = theme::mixerScaleFontHeight + 1.0f; // minimum spacing between labels

bool isUp(double db) noexcept { return db > MeterScale::minDb; }
} // namespace

ChannelMeter::ChannelMeter(juce::String whatItMeters) : what(std::move(whatItMeters))
{
    setOpaque(false);
    setRepaintsOnMouseActivity(false);
    for (auto& h : holds)
        h.reset();
}

int ChannelMeter::getPreferredWidth() noexcept
{
    // Scale, then the two bars inside a 1 px outline.
    return theme::mixerScaleWidth + 2 * theme::mixerMeterBarWidth + static_cast<int>(barGap) + 2;
}

void ChannelMeter::layoutBesideFader(juce::Rectangle<int> area, juce::Slider& fader, ChannelMeter& meter)
{
    auto meterArea = area.removeFromRight(getPreferredWidth());
    fader.setBounds(area.withTrimmedTop(theme::mixerReadoutHeight + 1));
    meter.setFader(&fader);
    meter.setBounds(meterArea.withBottom(fader.getBottom()));
}

void ChannelMeter::setFader(const juce::Slider* f)
{
    fader = f;
    repaint();
}

ChannelMeter::Layout ChannelMeter::computeLayout() const
{
    Layout l;
    auto r = getLocalBounds().toFloat();
    l.readout = r.removeFromTop(static_cast<float>(theme::mixerReadoutHeight));

    // The scale's ends: exactly where the fader draws +6 dB and -inf, in our coordinates.
    l.top = l.readout.getBottom() + static_cast<float>(theme::mixerClipHeight) + 3.0f;
    l.bottom = r.getBottom() - 1.0f;
    if (fader != nullptr && fader->getHeight() > 0)
    {
        const auto yOf = [this](double db)
        { return getLocalPoint(fader, juce::Point<float>(0.0f, fader->getPositionOfValue(db))).y; };
        l.top = yOf(MeterScale::maxDb);
        l.bottom = yOf(MeterScale::minDb);
    }

    const auto barsWidth = 2.0f * static_cast<float>(theme::mixerMeterBarWidth) + barGap + 2.0f;
    l.bars = r.removeFromRight(barsWidth).withTop(l.top - 1.0f).withBottom(l.bottom + 1.0f);
    l.scale = r;

    auto inner = l.bars.reduced(1.0f);
    const auto barW = static_cast<float>(theme::mixerMeterBarWidth);
    l.bar[0] = inner.removeFromLeft(barW);
    l.bar[1] = inner.removeFromRight(barW);

    // Clip lights just above the bars, below the readout.
    const auto clipH = static_cast<float>(theme::mixerClipHeight);
    const auto clipY = juce::jmax(l.readout.getBottom() + 1.0f, l.bars.getY() - clipH - 1.0f);
    for (size_t ch = 0; ch < 2; ++ch)
        l.clip[ch] = l.bar[ch].withY(clipY).withHeight(clipH);
    return l;
}

void ChannelMeter::updateGradient(float top, float bottom)
{
    if (juce::approximatelyEqual(top, gradientTop) && juce::approximatelyEqual(bottom, gradientBottom))
        return;
    gradientTop = top;
    gradientBottom = bottom;

    // Bottom to top along the meter, so a stop's position is the dB value's proportion of the scale.
    const auto at = [](double db) { return MeterScale::toProportion(db); };
    gradient = juce::ColourGradient(theme::meterLow, 0.0f, bottom, theme::meterHigh, 0.0f, top, false);
    gradient.addColour(at(MeterScale::yellowDb - 6.0), theme::meterLow);
    gradient.addColour(at(MeterScale::yellowDb), theme::meterMid);
    gradient.addColour(at(MeterScale::redDb - 3.0), theme::meterMid);
    gradient.addColour(at(MeterScale::redDb), theme::meterHigh);
}

void ChannelMeter::resized()
{
    const auto l = computeLayout();
    updateGradient(l.top, l.bottom);
}

void ChannelMeter::setLevels(float left, float right)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const std::array<float, 2> input{left, right};
    bool changed = false;

    for (size_t ch = 0; ch < 2; ++ch)
    {
        const auto level = juce::jmax(0.0f, input[ch]);
        const auto before = holds[ch].db;
        holds[ch].update(MeterScale::gainToDb(level), now);

        // Only changes that move something on screen count: levels below the scale all draw empty.
        const auto wasUp = isUp(MeterScale::gainToDb(levels[ch]));
        if (!juce::approximatelyEqual(level, levels[ch]) && (wasUp || isUp(MeterScale::gainToDb(level))))
            changed = true;
        if (!juce::exactlyEqual(before, holds[ch].db) && (isUp(before) || isUp(holds[ch].db)))
            changed = true;
        levels[ch] = level;

        if (MeterScale::isClip(level) && !clipped[ch])
        {
            clipped[ch] = true;
            changed = true;
        }
        if (level > maxPeak)
        {
            // The readout shows tenths of a dB; repaint when that changes.
            changed = changed || MeterScale::formatPeak(MeterScale::gainToDb(level)) !=
                                     MeterScale::formatPeak(MeterScale::gainToDb(maxPeak));
            maxPeak = level;
        }
    }

    if (changed)
        repaint();
}

void ChannelMeter::resetPeaks()
{
    for (auto& h : holds)
        h.reset();
    clipped = {};
    maxPeak = 0.0f;
    repaint();
}

void ChannelMeter::mouseDown(const juce::MouseEvent& e)
{
    if (!e.mods.isPopupMenu())
        resetPeaks();
}

juce::String ChannelMeter::getTooltip()
{
    const auto l = computeLayout();
    const auto pos = getMouseXYRelative().toFloat();
    if (l.readout.contains(pos))
        return "Peak level: the highest " + what.toLowerCase() +
               " sample peak since you last clicked, in dBFS (red over 0 dB). Click to reset";
    if (pos.y < l.bars.getY())
        return "Clip lights (left, right): lit when the " + what.toLowerCase() +
               " goes over 0 dBFS, until clicked. Click to reset";
    if (l.scale.contains(pos))
        return "Scale in dB, for both the volume fader and the meter. Click to reset the peaks";
    return what + " level, left and right: sample peak in dBFS on the fader's scale, with a peak-hold "
                  "line. Click to reset the peaks and clip lights";
}

void ChannelMeter::paint(juce::Graphics& g)
{
    const auto l = computeLayout();
    if (!juce::approximatelyEqual(l.top, gradientTop) || !juce::approximatelyEqual(l.bottom, gradientBottom))
        updateGradient(l.top, l.bottom); // only if the fader moved without us being resized

    drawScale(g, l);
    drawBars(g, l);
    drawReadout(g, l);
}

void ChannelMeter::drawScale(juce::Graphics& g, const Layout& l) const
{
    if (l.bottom - l.top < 4.0f)
        return;

    const auto marks = MeterScale::layoutMarks(l.top, l.bottom, labelHeight);
    const auto left = l.scale.getX();
    const auto right = l.scale.getRight();
    const auto normalFont = theme::font(theme::mixerScaleFontHeight);
    const auto zeroFont = theme::font(theme::mixerScaleFontHeight, true);

    for (const auto& m : marks)
    {
        const bool zero = juce::exactlyEqual(m.db, 0.0);
        const auto colour = zero ? theme::mixerScaleZero : theme::mixerScaleTick;
        // Snap to the pixel grid so 1 px ticks stay crisp; the 0 dB tick is longer and heavier.
        const auto y = std::round(m.y * 2.0f) * 0.5f;
        const auto thickness = zero ? 1.5f : 1.0f;
        const auto len = zero ? tickLength + 1.0f : tickLength;

        if (m.showTick)
        {
            g.setColour(colour);
            g.fillRect(left, y - thickness * 0.5f, len, thickness);
            g.fillRect(right - len, y - thickness * 0.5f, len, thickness);
        }
        if (m.showLabel)
        {
            g.setColour(zero ? theme::mixerScaleZero : theme::mixerScaleText);
            g.setFont(zero ? zeroFont : normalFont);
            g.drawText(MeterScale::markLabel(m.db),
                       juce::Rectangle<float>(left + tickLength, y - labelHeight * 0.5f,
                                              l.scale.getWidth() - 2.0f * tickLength, labelHeight),
                       juce::Justification::centred, false);
        }
    }
}

void ChannelMeter::drawBars(juce::Graphics& g, const Layout& l) const
{
    g.setColour(theme::outline);
    g.fillRect(l.bars);

    for (size_t ch = 0; ch < 2; ++ch)
    {
        const auto& bar = l.bar[ch];
        g.setColour(theme::mixerMeterBed);
        g.fillRect(bar);

        const auto levelDb = MeterScale::gainToDb(levels[ch]);
        if (isUp(levelDb))
        {
            const auto y = MeterScale::yForDb(levelDb, l.top, l.bottom);
            g.setGradientFill(gradient);
            g.fillRect(bar.withTop(y));
        }

        const auto holdDb = holds[ch].db;
        if (isUp(holdDb))
        {
            const auto y = MeterScale::yForDb(holdDb, l.top, l.bottom);
            g.setColour(theme::mixerMeterPeakHold);
            g.fillRect(bar.getX(), juce::jmax(bar.getY(), y - 0.5f), bar.getWidth(), 1.5f);
        }

        g.setColour(clipped[ch] ? theme::mixerClipOn : theme::mixerClipOff);
        g.fillRect(l.clip[ch]);
    }
}

void ChannelMeter::drawReadout(juce::Graphics& g, const Layout& l) const
{
    const auto box = l.readout.reduced(0.0f, 0.5f);
    g.setColour(theme::mixerReadoutBackground);
    g.fillRoundedRectangle(box, theme::cornerRadius);

    const auto db = MeterScale::gainToDb(maxPeak);
    const auto text = MeterScale::formatPeak(db);
    g.setColour(MeterScale::isClip(maxPeak) ? theme::mixerReadoutOver
                : text == "-inf"            ? theme::mixerReadoutSilent
                                            : theme::mixerReadoutText);
    g.setFont(theme::monoFont(theme::mixerReadoutFontHeight));
    g.drawText(text, box.reduced(2.0f, 0.0f), juce::Justification::centred, false);
}

} // namespace gedit::ui
