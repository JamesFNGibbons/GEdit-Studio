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

#include "UI/Stems/StemPreviewList.h"

#include "Engine/StemPreview.h"
#include "UI/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gedit::ui
{

namespace
{
constexpr int noteHeight = 18; // the hint or "Added below ..." line over the rows
constexpr int innerGap = 8;    // between a row's chip, name, button and waveform
constexpr int edgeGlowWidth = 18;

juce::Colour getStemColour(ai::Stem stem)
{
    switch (stem)
    {
        case ai::Stem::vocals: return theme::stemVocals;
        case ai::Stem::drums: return theme::stemDrums;
        case ai::Stem::bass: return theme::stemBass;
        case ai::Stem::other: return theme::stemOther;
        case ai::Stem::guitar: return theme::stemGuitar;
        case ai::Stem::piano: return theme::stemPiano;
        case ai::Stem::instrumental: return theme::stemInstrumental;
    }
    return theme::text;
}

constexpr const char* defaultNote =
    "Play a stem to hear what's separated so far, or click its waveform to start there.";
} // namespace

// =============================================================================================
/** A round play/stop toggle: a triangle when idle, a square on the accent while its stem plays. */
class StemPreviewList::PlayButton final : public juce::Button
{
public:
    PlayButton() : juce::Button("Play") { setWantsKeyboardFocus(false); }

    void paintButton(juce::Graphics& g, bool isHighlighted, bool isDown) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const bool on = getToggleState();
        const bool enabled = isEnabled();

        g.setColour(on ? theme::accent : (enabled && (isHighlighted || isDown) ? theme::controlHover : theme::control));
        g.fillEllipse(bounds);

        g.setColour(on ? theme::textOnAccent : (enabled ? theme::text : theme::textDim));
        const auto centre = bounds.getCentre();
        if (on)
        {
            g.fillRoundedRectangle(juce::Rectangle<float>(7.0f, 7.0f).withCentre(centre), 1.0f);
        }
        else
        {
            juce::Path triangle;
            triangle.addTriangle(centre.x - 2.5f, centre.y - 4.0f, centre.x - 2.5f, centre.y + 4.0f, centre.x + 4.5f,
                                 centre.y);
            g.fillPath(triangle);
        }
    }

private:
    JUCE_DECLARE_NON_COPYABLE(PlayButton)
};

// =============================================================================================
/** One stem: chip, name, play button and the live waveform. */
class StemPreviewList::Row final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Row(StemPreviewList& ownerList, size_t stemIndex, ai::Stem stemToShow)
        : owner(ownerList),
          index(stemIndex),
          stem(stemToShow),
          colour(getStemColour(stemToShow))
    {
        const auto name = ai::getStemName(stem);
        button.setTooltip("Play the " + name.toLowerCase() +
                          " separated so far, or stop it. Playing one stem stops the others.");
        button.onClick = [this] { owner.rowButtonClicked(index); };
        addAndMakeVisible(button);
        setTooltip(name + ": fills in as it is separated. Click the waveform to play from there.");
    }

    void setPlaying(bool playing) { button.setToggleState(playing, juce::dontSendNotification); }

    /** Takes in the peaks that have arrived since the last call and repaints. */
    void refresh()
    {
        const auto& shown = owner.preview;
        ranges = shown != nullptr ? shown->getReadyRanges(index) : std::vector<engine::StemPreview::Range>{};

        // Final audio replacing a draft (Ultra): every column is read again.
        const auto latest = shown != nullptr ? shown->getRevision(index) : 0u;
        if (latest != revision)
        {
            revision = latest;
            std::fill(columnReady.begin(), columnReady.end(), false);
        }
        updateColumns();
        button.setEnabled(shown != nullptr && shown->getNumSamplesAudible(index) > 0);
        setMouseCursor(button.isEnabled() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds();
        chip = area.removeFromLeft(theme::stemsPreviewChipWidth);
        area.removeFromLeft(innerGap);
        label = area.removeFromLeft(theme::stemsPreviewNameWidth);
        button.setBounds(area.removeFromLeft(theme::stemsPreviewButtonSize)
                             .withSizeKeepingCentre(theme::stemsPreviewButtonSize, theme::stemsPreviewButtonSize));
        area.removeFromLeft(innerGap);
        wave = area;
        columns.clear();
        columnReady.clear();
        refresh();
    }

    void paint(juce::Graphics& g) override
    {
        const auto& shown = owner.preview;

        g.setColour(colour);
        g.fillRoundedRectangle(chip.toFloat().reduced(0.0f, 5.0f), 2.0f);
        g.setColour(theme::text);
        g.setFont(theme::font(theme::stemsTextHeight, true));
        g.drawText(ai::getStemName(stem), label, juce::Justification::centredLeft, true);

        const auto bed = wave.toFloat();
        g.setColour(theme::stemsPreviewBed);
        g.fillRoundedRectangle(bed, theme::cornerRadius * 2.0f);

        const bool started = shown != nullptr && shown->hasStarted();
        const auto length = started ? shown->getLength() : juce::int64{0};
        const auto toX = [&bed, length](juce::int64 sample)
        {
            const auto fraction = length > 0 ? static_cast<double>(sample) / static_cast<double>(length) : 0.0;
            return bed.getX() + static_cast<float>(juce::jlimit(0.0, 1.0, fraction)) * bed.getWidth();
        };

        // Still to come: a dim bed with a centre line, everywhere outside the ready stretches (which
        // may start anywhere: a separation from the playhead wraps round to the start).
        const auto midY = bed.getCentreY();
        juce::int64 from = 0;
        const auto drawPending = [&](juce::int64 start, juce::int64 end)
        {
            if (end <= start && length > 0)
                return;
            const auto left = length > 0 ? toX(start) : bed.getX();
            const auto right = length > 0 ? toX(end) : bed.getRight();
            g.setColour(theme::stemsPreviewPending);
            g.fillRect(juce::Rectangle<float>(left, bed.getY(), right - left, bed.getHeight()));
            g.setColour(theme::stemsPreviewCentreLine);
            g.fillRect(juce::Rectangle<float>(left, midY - 0.5f, right - left, 1.0f));
        };
        for (const auto& range : ranges)
        {
            drawPending(from, range.start);
            from = range.end;
        }
        drawPending(from, length);

        // Separated: one bar per pixel column, min to max, in the stem's colour.
        const auto halfHeight = bed.getHeight() * 0.5f - 2.0f;
        g.setColour(colour.withAlpha(theme::stemsPreviewWaveAlpha));
        for (size_t x = 0; x < columns.size(); ++x)
        {
            if (!columnReady[x])
                continue;
            const auto top = midY - juce::jlimit(0.0f, 1.0f, columns[x].maximum) * halfHeight;
            const auto bottom = midY - juce::jlimit(-1.0f, 0.0f, columns[x].minimum) * halfHeight;
            g.fillRect(
                juce::Rectangle<float>(bed.getX() + static_cast<float>(x), top, 1.0f, std::max(1.0f, bottom - top)));
        }

        if (ranges.empty())
        {
            g.setColour(theme::textDim);
            g.setFont(theme::font(theme::stemsHintHeight));
            g.drawText(getWaitingText(), wave.reduced(8, 0), juce::Justification::centredLeft, true);
        }

        // The generating edge: a soft band that pulses behind a bright line, where the separator is
        // writing, while there is more to come.
        const auto edge = started ? shown->getLastWrittenEnd(index) : juce::int64{-1};
        if (owner.running && edge > 0 && edge < length && !shown->isComplete())
        {
            const auto edgeX = toX(edge);
            const auto phase = static_cast<float>(juce::Time::getMillisecondCounter() % 1200u) / 1200.0f;
            const auto pulse = 0.6f + 0.4f * std::sin(phase * juce::MathConstants<float>::twoPi);
            const auto glow = theme::stemsPreviewEdgeGlow.withMultipliedAlpha(pulse);
            const auto glowLeft = std::max(bed.getX(), edgeX - static_cast<float>(edgeGlowWidth));
            g.setGradientFill(juce::ColourGradient(glow.withAlpha(0.0f), glowLeft, midY, glow, edgeX, midY, false));
            g.fillRect(juce::Rectangle<float>(glowLeft, bed.getY(), edgeX - glowLeft, bed.getHeight()));
            g.setColour(theme::stemsPreviewEdge);
            g.fillRect(juce::Rectangle<float>(edgeX - theme::stemsPreviewEdgeWidth * 0.5f, bed.getY(),
                                              theme::stemsPreviewEdgeWidth, bed.getHeight()));
        }

        // Where this stem's audition is.
        if (owner.auditioning == index && length > 0 && shown->getSampleRate() > 0.0)
        {
            const auto x = toX(static_cast<juce::int64>(owner.auditionSeconds * shown->getSampleRate()));
            g.setColour(theme::stemsPreviewPlayhead);
            g.fillRect(juce::Rectangle<float>(x - 0.5f, bed.getY(), 1.0f, bed.getHeight()));
        }

        // A draft (Ultra's first pass) still showing: say so, and which pass is refining it.
        const auto tag = getDraftTag();
        if (tag.isNotEmpty())
        {
            const auto tagFont = theme::font(theme::stemsPreviewTagTextHeight);
            const auto textWidth = juce::GlyphArrangement::getStringWidthInt(tagFont, tag);
            const auto tagWidth = juce::jmin(wave.getWidth(), textWidth + 2 * theme::stemsPreviewTagPadding);
            const auto tagArea = juce::Rectangle<int>(wave.getRight() - tagWidth, wave.getY(), tagWidth,
                                                      juce::jmin(wave.getHeight(), theme::stemsPreviewTagHeight));
            g.setColour(theme::stemsPreviewTagBack);
            g.fillRoundedRectangle(tagArea.toFloat(), theme::cornerRadius * 2.0f);
            g.setColour(theme::textDim);
            g.setFont(tagFont);
            g.drawText(tag, tagArea.reduced(theme::stemsPreviewTagPadding, 0), juce::Justification::centred, true);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto& shown = owner.preview;
        if (shown == nullptr || !wave.contains(e.getPosition()) || wave.getWidth() <= 0)
            return;
        const auto fraction = static_cast<double>(e.x - wave.getX()) / static_cast<double>(wave.getWidth());
        const auto sample = static_cast<juce::int64>(fraction * static_cast<double>(shown->getLength()));
        // Only where it is separated: the stretch under the click.
        if (shown->getNumSamplesAudible(index) > 0 && engine::StemPreview::findRange(ranges, sample).has_value())
            owner.play(index, std::max(juce::int64{0}, sample));
    }

private:
    /** What an empty waveform says: the phase the separation is in. */
    juce::String getWaitingText() const
    {
        const auto& shown = owner.preview;
        if (!owner.running)
            return "Not separated";
        const auto phase = shown != nullptr ? shown->getPhase() : std::nullopt;
        const bool onGpu = shown != nullptr && shown->isOnGpu();
        if (!phase.has_value())
            return juce::String(juce::CharPointer_UTF8("Starting\xe2\x80\xa6"));
        switch (*phase)
        {
            case ai::SeparationPhase::preparing:
                return juce::String(
                    juce::CharPointer_UTF8(onGpu ? "Preparing the GPU\xe2\x80\xa6" : "Loading the model\xe2\x80\xa6"));
            case ai::SeparationPhase::checking:
                return juce::String(juce::CharPointer_UTF8("Checking the GPU\xe2\x80\xa6"));
            case ai::SeparationPhase::separating: break;
        }
        return juce::String(juce::CharPointer_UTF8("Separating\xe2\x80\xa6"));
    }

    /** "Draft" while a separation of several passes (Ultra) fills this row with its first pass,
        "Refining (2 of 3)" while the later passes run, and nothing once the final audio has
        replaced the draft (or for a single model). */
    juce::String getDraftTag() const
    {
        const auto& shown = owner.preview;
        if (!owner.running || shown == nullptr || !shown->hasStarted() || !shown->isDraft(index))
            return {};
        const auto numPasses = shown->getNumPasses();
        const auto pass = shown->getPass();
        if (numPasses <= 1)
            return {};
        if (pass <= 1)
            return "Draft";
        return "Refining (" + juce::String(pass) + " of " + juce::String(numPasses) + ")";
    }

    /** Fills in the columns (one min/max per pixel of the waveform) whose peaks have all arrived,
        wherever they are. A column is computed once. */
    void updateColumns()
    {
        const auto& shown = owner.preview;
        const auto width = wave.getWidth();
        if (shown == nullptr || !shown->hasStarted() || width <= 0)
        {
            columns.clear();
            columnReady.clear();
            return;
        }
        const auto total = shown->getNumPeaks();
        if (total != columnsPeaks || columns.size() != static_cast<size_t>(width))
        {
            columns.assign(static_cast<size_t>(width), {});
            columnReady.assign(static_cast<size_t>(width), false);
            columnsPeaks = total;
        }
        if (total <= 0 || ranges.empty())
            return;

        const auto length = shown->getLength();
        const auto w = static_cast<juce::int64>(width);
        const auto peaks = static_cast<juce::int64>(total);
        for (size_t x = 0; x < columns.size(); ++x)
        {
            if (columnReady[x])
                continue;
            const auto first = static_cast<int>(static_cast<juce::int64>(x) * peaks / w);
            const auto last = std::max(first + 1, static_cast<int>((static_cast<juce::int64>(x) + 1) * peaks / w));
            bool ready = true;
            for (int p = first; p < last && ready; ++p)
                ready = engine::StemPreview::isPeakCovered(ranges, p, length);
            if (!ready)
                continue;

            auto column = shown->getPeak(index, first);
            for (int p = first + 1; p < last; ++p)
            {
                const auto peak = shown->getPeak(index, p);
                column.minimum = std::min(column.minimum, peak.minimum);
                column.maximum = std::max(column.maximum, peak.maximum);
            }
            columns[x] = column;
            columnReady[x] = true;
        }
    }

    StemPreviewList& owner;
    const size_t index;
    const ai::Stem stem;
    const juce::Colour colour;
    PlayButton button;
    juce::Rectangle<int> chip, label, wave;
    std::vector<engine::StemPreview::Range> ranges; // ready, as of the last refresh()
    std::vector<engine::StemPreview::Peak> columns;
    std::vector<bool> columnReady;
    int columnsPeaks = 0;

    std::uint32_t revision = 0; // the preview's, as of the columns

    JUCE_DECLARE_NON_COPYABLE(Row)
};

// =============================================================================================
StemPreviewList::StemPreviewList() = default;

StemPreviewList::~StemPreviewList() { stopTimer(); }

void StemPreviewList::setPreview(std::shared_ptr<const engine::StemPreview> newPreview)
{
    if (newPreview == preview)
        return;
    stop();
    rows.clear();
    preview = std::move(newPreview);
    note = {};

    if (preview != nullptr)
    {
        const auto& stems = preview->getStems();
        for (size_t i = 0; i < stems.size(); ++i)
            addAndMakeVisible(rows.add(new Row(*this, i, stems[i])));
    }
    resized();
    updateTimer();
    repaint();
}

void StemPreviewList::setRunning(bool shouldRun)
{
    if (running == shouldRun)
        return;
    running = shouldRun;
    for (auto* row : rows)
        row->refresh(); // the last peaks, and the edge goes
    updateTimer();
}

void StemPreviewList::setNote(const juce::String& newNote)
{
    note = newNote;
    repaint(noteArea);
}

int StemPreviewList::getHeightFor(size_t numStems)
{
    if (numStems == 0)
        return 0;
    const auto n = static_cast<int>(numStems);
    return noteHeight + n * theme::stemsPreviewRowHeight + (n - 1) * theme::stemsPreviewRowGap;
}

void StemPreviewList::auditionStopped()
{
    if (!auditioning.has_value())
        return;
    auditioning.reset();
    for (auto* row : rows)
        row->setPlaying(false);
    updateTimer();
    repaint();
}

void StemPreviewList::resized()
{
    auto area = getLocalBounds();
    noteArea = area.removeFromTop(noteHeight);
    for (auto* row : rows)
    {
        row->setBounds(area.removeFromTop(theme::stemsPreviewRowHeight));
        area.removeFromTop(theme::stemsPreviewRowGap);
    }
}

void StemPreviewList::paint(juce::Graphics& g)
{
    if (rows.isEmpty())
        return;
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::stemsHintHeight));
    g.drawText(note.isNotEmpty() ? note : juce::String(defaultNote), noteArea, juce::Justification::centredLeft, true);
}

void StemPreviewList::timerCallback()
{
    if (auditioning.has_value())
    {
        const auto position = getAuditionPosition ? getAuditionPosition() : std::optional<double>{};
        if (position.has_value())
            auditionSeconds = *position;
        else
            auditionStopped(); // it ended, or another preview took over
    }

    for (auto* row : rows)
        row->refresh();
    updateTimer();
}

void StemPreviewList::updateTimer()
{
    const bool animate = !rows.isEmpty() && (running || auditioning.has_value());
    if (animate && !isTimerRunning())
        startTimerHz(theme::stemsPreviewFps);
    else if (!animate && isTimerRunning())
        stopTimer();
}

void StemPreviewList::rowButtonClicked(size_t stem)
{
    if (auditioning == stem)
    {
        stop();
        return;
    }
    // From the start, or from the first stretch that is ready (a separation from the playhead).
    const auto range = preview != nullptr ? preview->getAudibleRange(stem, 0) : std::nullopt;
    play(stem, range.has_value() ? range->start : 0);
}

void StemPreviewList::play(size_t stem, juce::int64 startSample)
{
    const bool playing = onAudition && onAudition(stem, startSample);
    auditioning = playing ? std::optional<size_t>(stem) : std::nullopt;
    auditionSeconds = playing && preview != nullptr && preview->getSampleRate() > 0.0
                          ? static_cast<double>(startSample) / preview->getSampleRate()
                          : 0.0;
    for (size_t i = 0; i < static_cast<size_t>(rows.size()); ++i)
        rows[static_cast<int>(i)]->setPlaying(auditioning == i);
    updateTimer();
    repaint();
}

void StemPreviewList::stop()
{
    if (!auditioning.has_value())
        return;
    if (onStopAudition)
        onStopAudition();
    auditionStopped();
}

} // namespace gedit::ui
