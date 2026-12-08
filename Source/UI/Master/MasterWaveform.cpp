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

#include "UI/Master/MasterWaveform.h"

#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
using Bucket = engine::WaveformPeaks::Bucket;

constexpr int toolbarButtonWidth = 54;
constexpr float clickSlopPx = 3.0f;     // a press that moves less than this is a click (seek)
constexpr float overHeadroom = 0.9999f; // "at the ceiling" allows for the last bit of rounding
constexpr float scaleHeadroom = 1.05f;  // room above the loudest peak

/** The overview's colour mapping (see OverviewStrip): the same weights, so the two read alike. */
const dsp::analysis::BandWaveform::ColourMapping& colourMapping()
{
    static const dsp::analysis::BandWaveform::ColourMapping mapping{
        theme::overviewLowWeight, theme::overviewMidWeight, theme::overviewHighWeight, theme::overviewColourContrast};
    return mapping;
}

/** The additive blend of the three band colours for a bin. */
juce::Colour bandColour(const dsp::analysis::BandWaveform::Bin& bin, float brightness)
{
    const auto mix = dsp::analysis::BandWaveform::colourMix(bin, colourMapping());
    const auto channel = [&](float low, float mid, float high)
    { return juce::jlimit(0.0f, 1.0f, (mix[0] * low + mix[1] * mid + mix[2] * high) * brightness); };
    const auto& l = theme::overviewLow;
    const auto& m = theme::overviewMid;
    const auto& h = theme::overviewHigh;
    return juce::Colour::fromFloatRGBA(channel(l.getFloatRed(), m.getFloatRed(), h.getFloatRed()),
                                       channel(l.getFloatGreen(), m.getFloatGreen(), h.getFloatGreen()),
                                       channel(l.getFloatBlue(), m.getFloatBlue(), h.getFloatBlue()), 1.0f);
}

juce::String formatDb(float db) { return juce::String(db, 1) + " dB"; }
} // namespace

MasterWaveform::MasterWaveform(model::Edit& e, engine::AudioEngine& ae)
    : edit(e),
      engine(ae),
      overlayButton("Overlay", theme::abOriginal),
      dbButton("dB", theme::accent),
      colourButton("RGB", theme::accent)
{
    setOpaque(true);
    setTooltip("The master's waveform: real peaks and troughs, RMS inside, red at or over the ceiling. Scroll to "
               "zoom around the mouse, drag to scroll, click to move the playhead, double-click to see the whole "
               "track. Click or drag the strip at the bottom to move the view.");

    overlayButton.setTooltip("Overlay: show the Original as a ghost behind the Mastered, at the same scale (not "
                             "level-matched), so you can see which peaks the master flattens.");
    dbButton.setTooltip("dB: draw the amplitude on a decibel scale, so quiet passages are easier to see. Off draws it "
                        "linear, as DJ software does.");
    colourButton.setTooltip("RGB: colour the waveform by frequency, like Rekordbox: red for bass and kicks, green for "
                            "mids and vocals, blue for hats and highs.");
    overlayButton.onClick = [this]
    {
        overlay = !overlay;
        updateButtons();
    };
    dbButton.onClick = [this]
    {
        dbScale = !dbScale;
        updateButtons();
    };
    colourButton.onClick = [this]
    {
        bandColours = !bandColours;
        updateButtons();
    };
    for (auto* b : {&overlayButton, &dbButton, &colourButton})
    {
        b->setClickingTogglesState(false);
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    }

    bypassed = edit.getMaster().chainBypassed;
    renderedState = edit.getProjectState();
    renderedState.master.chainBypassed = false;
    renderedState.loop = {};
    edit.addListener(this);
    updateButtons();
    scheduleRender();
}

MasterWaveform::~MasterWaveform()
{
    edit.removeListener(this);
    debounce.stopTimer();
    jobs.cancelAll();
}

// --- rendering ----------------------------------------------------------------------------------
void MasterWaveform::editChanged()
{
    // The A/B switch only changes which version is shown; the loop brace isn't rendered at all.
    auto state = edit.getProjectState();
    const auto nowBypassed = state.master.chainBypassed;
    state.master.chainBypassed = false;
    state.loop = {};
    if (!(state == renderedState))
    {
        renderedState = std::move(state);
        scheduleRender();
    }
    if (nowBypassed != bypassed)
    {
        bypassed = nowBypassed;
        updateReadout();
        repaint();
    }
}

void MasterWaveform::scheduleRender()
{
    if (!isShowing())
    {
        renderPending = true;
        return;
    }
    renderPending = false;
    debounce.startTimer(theme::masterWaveDebounceMs);
    repaint(getToolbarArea());
}

void MasterWaveform::startRender()
{
    debounce.stopTimer();
    if (renderJob != 0)
        jobs.cancel(renderJob); // stale: its completion is ignored

    // The engine has already published the change (it hears of edits first), so this is exactly what
    // playback plays.
    auto playback = engine.getPlaybackAudio();
    if (playback.snapshot == nullptr)
    {
        // The engine may not have published the arrangement yet: try again shortly while there is one.
        if (!edit.getTracks().empty())
            debounce.startTimer(theme::masterWaveDebounceMs);
        return;
    }
    engine::MasterPreviewRequest request;
    request.snapshot = std::move(playback.snapshot);
    request.audio = std::move(playback.audio);

    auto job = std::make_unique<engine::MasterPreviewJob>(std::move(request));
    auto result = job->getResult();
    const auto thisGeneration = ++generation;
    renderJob = jobs.add(std::move(job),
                         [this, result, thisGeneration](const juce::Result& outcome)
                         {
                             if (thisGeneration != generation)
                                 return; // superseded by a newer render
                             renderJob = 0;
                             renderError = outcome.wasOk() ? juce::String() : outcome.getErrorMessage();
                             if (outcome.wasOk())
                                 setPreview(result);
                             repaint();
                         });
    repaint(getToolbarArea());
}

void MasterWaveform::setPreview(std::shared_ptr<const engine::MasterPreview> next)
{
    const auto previousTotal = getTotalSamples();
    preview = std::move(next);
    assessment = preview != nullptr ? preview->assess() : engine::OverCompression{};

    amplitudeTop = 1.0f;
    ceilingGain = 1.0f;
    if (preview != nullptr && !preview->isEmpty())
    {
        auto loudest = preview->original->peaks.getPeak();
        if (preview->mastered != nullptr)
            loudest = juce::jmax(loudest, preview->mastered->peaks.getPeak());
        amplitudeTop = juce::jmax(1.0f, loudest) * scaleHeadroom;
        if (preview->ceilingDb.has_value())
            ceilingGain = juce::Decibels::decibelsToGain(*preview->ceilingDb);
    }

    // Keep the view where it was unless it is new or the track changed length a lot.
    const auto total = getTotalSamples();
    if (viewLength <= 0.0 || previousTotal <= 0.0 || std::abs(total - previousTotal) > 0.25 * previousTotal)
        setView(0.0, total);
    else
        setView(viewStart, viewLength);
    updateReadout();
    repaint();
}

void MasterWaveform::visibilityChanged() { updateTimer(); }
void MasterWaveform::parentHierarchyChanged() { updateTimer(); }

void MasterWaveform::updateTimer()
{
    if (isShowing())
    {
        startTimerHz(theme::masterWavePlayheadHz);
        if (renderPending)
            scheduleRender();
    }
    else
        stopTimer();
}

void MasterWaveform::timerCallback()
{
    const auto playhead = getPlayheadSample();
    if (playhead < 0.0)
        return;

    // Follow the playhead while playing, a page at a time, as DJ software does.
    if (engine.isPlaying() && viewLength > 0.0 && (playhead < viewStart || playhead > viewStart + viewLength))
        setView(playhead - viewLength * 0.1, viewLength);

    const auto wave = getWaveArea();
    const auto x = xForSample(playhead, wave);
    if (std::abs(x - lastPlayheadX) >= 1.0f)
    {
        const auto strip = [](float px, juce::Rectangle<int> area)
        { return area.withX(juce::roundToInt(px) - 2).withWidth(5); };
        auto full = wave.getUnion(getReductionArea());
        if (lastPlayheadX >= 0.0f)
            repaint(strip(lastPlayheadX, full));
        repaint(strip(x, full));
        lastPlayheadX = x;
    }

    const auto overviewArea = getOverviewArea();
    const auto total = getTotalSamples();
    if (total > 0.0)
    {
        const auto ox = static_cast<float>(overviewArea.getX()) +
                        static_cast<float>(playhead / total) * static_cast<float>(overviewArea.getWidth());
        if (std::abs(ox - lastOverviewPlayheadX) >= 1.0f)
        {
            repaint(overviewArea);
            lastOverviewPlayheadX = ox;
        }
    }
}

// --- view ---------------------------------------------------------------------------------------
bool MasterWaveform::showingOriginal() const noexcept { return bypassed; }

const engine::MasterPreviewVersion* MasterWaveform::getShownVersion() const noexcept
{
    if (preview == nullptr || preview->isEmpty())
        return nullptr;
    return showingOriginal() || preview->mastered == nullptr ? preview->original.get() : preview->mastered.get();
}

double MasterWaveform::getTotalSamples() const noexcept
{
    return preview != nullptr && !preview->isEmpty()
               ? static_cast<double>(preview->original->peaks.getLengthInSamples())
               : 0.0;
}

double MasterWaveform::getMinViewLength() const noexcept
{
    // Deepest zoom: one level-0 bucket masterWaveMaxBucketPx pixels wide.
    const auto width = juce::jmax(1, getWaveArea().getWidth());
    return static_cast<double>(width) * static_cast<double>(engine::WaveformPeaks::samplesPerBucket) /
           static_cast<double>(theme::masterWaveMaxBucketPx);
}

void MasterWaveform::setView(double start, double length)
{
    const auto total = getTotalSamples();
    if (total <= 0.0)
    {
        viewStart = 0.0;
        viewLength = 0.0;
        return;
    }
    viewLength = juce::jlimit(juce::jmin(getMinViewLength(), total), total, length);
    viewStart = juce::jlimit(0.0, total - viewLength, start);
    lastPlayheadX = -1.0f;
    updateReadout();
    repaint();
}

void MasterWaveform::zoomAround(float x, double factor)
{
    const auto wave = getWaveArea();
    if (viewLength <= 0.0 || wave.getWidth() <= 0 || factor <= 0.0)
        return;
    const auto proportion = juce::jlimit(
        0.0, 1.0, static_cast<double>(x - static_cast<float>(wave.getX())) / static_cast<double>(wave.getWidth()));
    const auto anchor = viewStart + proportion * viewLength;
    const auto total = getTotalSamples();
    const auto length = juce::jlimit(juce::jmin(getMinViewLength(), total), total, viewLength * factor);
    setView(anchor - proportion * length, length);
}

void MasterWaveform::centreViewOn(float overviewX)
{
    const auto area = getOverviewArea();
    if (area.getWidth() <= 0)
        return;
    const auto proportion = juce::jlimit(0.0, 1.0,
                                         static_cast<double>(overviewX - static_cast<float>(area.getX())) /
                                             static_cast<double>(area.getWidth()));
    setView(proportion * getTotalSamples() - viewLength * 0.5, viewLength);
}

double MasterWaveform::sampleAtX(float x) const noexcept
{
    const auto wave = getWaveArea();
    if (wave.getWidth() <= 0)
        return viewStart;
    return viewStart +
           static_cast<double>(x - static_cast<float>(wave.getX())) / static_cast<double>(wave.getWidth()) * viewLength;
}

float MasterWaveform::xForSample(double sample, juce::Rectangle<int> area) const noexcept
{
    if (viewLength <= 0.0)
        return static_cast<float>(area.getX());
    return static_cast<float>(area.getX()) +
           static_cast<float>((sample - viewStart) / viewLength * static_cast<double>(area.getWidth()));
}

void MasterWaveform::seekTo(double sample)
{
    if (preview == nullptr || preview->snapshot == nullptr || preview->snapshot->secondsPerBeat <= 0.0 ||
        preview->sampleRate <= 0.0)
        return;
    const auto seconds = juce::jlimit(0.0, getTotalSamples(), sample) / preview->sampleRate;
    engine.setPositionBeats(seconds / preview->snapshot->secondsPerBeat);
    lastPlayheadX = -1.0f;
    repaint();
}

double MasterWaveform::getPlayheadSample() const noexcept
{
    if (preview == nullptr || preview->snapshot == nullptr || preview->sampleRate <= 0.0)
        return -1.0;
    return engine.getPositionBeats() * preview->snapshot->secondsPerBeat * preview->sampleRate;
}

void MasterWaveform::updateReadout()
{
    readout = {};
    const auto* version = getShownVersion();
    if (version == nullptr || viewLength <= 0.0)
        return;
    const auto start = static_cast<juce::int64>(viewStart);
    const auto end = static_cast<juce::int64>(std::ceil(viewStart + viewLength));
    const auto visible = version->peaks.summarise(start, end);
    readout = "Crest " + formatDb(engine::WaveformPeaks::getCrestDb(visible)) + " (visible)";
    if (const auto plr = version->getPlrDb(); plr > 0.0f)
        readout << juce::String::fromUTF8("  \xc2\xb7  PLR ") << formatDb(plr) << " (track)";
    repaint(getToolbarArea());
}

void MasterWaveform::updateButtons()
{
    overlayButton.setToggleState(overlay, juce::dontSendNotification);
    dbButton.setToggleState(dbScale, juce::dontSendNotification);
    colourButton.setToggleState(bandColours, juce::dontSendNotification);
    repaint();
}

// --- layout -------------------------------------------------------------------------------------
juce::Rectangle<int> MasterWaveform::getToolbarArea() const
{
    return getLocalBounds().removeFromTop(theme::masterWaveToolbarHeight);
}

juce::Rectangle<int> MasterWaveform::getOverviewArea() const
{
    return getLocalBounds().removeFromBottom(theme::masterWaveOverviewHeight);
}

juce::Rectangle<int> MasterWaveform::getReductionArea() const
{
    auto area = getLocalBounds();
    area.removeFromBottom(theme::masterWaveOverviewHeight + 2);
    return area.removeFromBottom(theme::masterWaveGrLaneHeight);
}

juce::Rectangle<int> MasterWaveform::getWaveArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop(theme::masterWaveToolbarHeight + 2);
    area.removeFromBottom(theme::masterWaveOverviewHeight + 2 + theme::masterWaveGrLaneHeight + 2);
    return area;
}

void MasterWaveform::resized()
{
    auto bar = getToolbarArea().reduced(0, 2);
    for (auto* b : {&overlayButton, &dbButton, &colourButton})
    {
        b->setBounds(bar.removeFromLeft(toolbarButtonWidth));
        bar.removeFromLeft(4);
    }
    setView(viewStart, viewLength > 0.0 ? viewLength : getTotalSamples());
}

// --- mouse --------------------------------------------------------------------------------------
void MasterWaveform::mouseDown(const juce::MouseEvent& e)
{
    dragMoved = false;
    drag = Drag::none;
    if (getTotalSamples() <= 0.0)
        return;
    if (getOverviewArea().contains(e.getPosition()))
    {
        drag = Drag::overview;
        centreViewOn(e.position.x);
    }
    else if (getWaveArea().contains(e.getPosition()) || getReductionArea().contains(e.getPosition()))
    {
        drag = Drag::wave;
        dragStartView = viewStart;
    }
}

void MasterWaveform::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == Drag::overview)
    {
        centreViewOn(e.position.x);
        return;
    }
    if (drag != Drag::wave)
        return;
    const auto dx = e.position.x - e.mouseDownPosition.x;
    if (std::abs(dx) >= clickSlopPx)
        dragMoved = true;
    if (!dragMoved)
        return;
    const auto width = juce::jmax(1, getWaveArea().getWidth());
    setView(dragStartView - static_cast<double>(dx) / static_cast<double>(width) * viewLength, viewLength);
}

void MasterWaveform::mouseUp(const juce::MouseEvent& e)
{
    if (drag == Drag::wave && !dragMoved && e.getNumberOfClicks() < 2)
        seekTo(sampleAtX(e.position.x));
    drag = Drag::none;
}

void MasterWaveform::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (getWaveArea().contains(e.getPosition()))
        setView(0.0, getTotalSamples());
}

void MasterWaveform::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (getTotalSamples() <= 0.0)
        return;
    // Sideways (or shift + wheel) scrolls; up and down zooms around the mouse.
    const auto sideways = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) || e.mods.isShiftDown();
    if (sideways)
    {
        const auto delta = std::abs(wheel.deltaX) > 0.0f ? wheel.deltaX : wheel.deltaY;
        setView(viewStart - static_cast<double>(delta) * viewLength * 0.5, viewLength);
        return;
    }
    zoomAround(e.position.x, std::exp(-static_cast<double>(wheel.deltaY) * 2.0));
}

void MasterWaveform::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    if (scaleFactor > 0.0f)
        zoomAround(e.position.x, 1.0 / static_cast<double>(scaleFactor));
}

// --- painting -----------------------------------------------------------------------------------
float MasterWaveform::yFor(float value, float centre, float halfHeight) const noexcept
{
    const auto magnitude = std::abs(value);
    float proportion = 0.0f;
    if (dbScale)
    {
        const auto top = juce::Decibels::gainToDecibels(amplitudeTop);
        const auto db = juce::Decibels::gainToDecibels(magnitude, -theme::masterWaveDbRange);
        proportion = (db + theme::masterWaveDbRange) / (top + theme::masterWaveDbRange);
    }
    else
        proportion = magnitude / amplitudeTop;
    proportion = juce::jlimit(0.0f, 1.0f, proportion);
    return value >= 0.0f ? centre - proportion * halfHeight : centre + proportion * halfHeight;
}

void MasterWaveform::paint(juce::Graphics& g)
{
    g.fillAll(theme::masterBackground);
    paintToolbar(g, getToolbarArea());
    paintWave(g, getWaveArea());
    paintReduction(g, getReductionArea());
    paintOverview(g, getOverviewArea());
}

void MasterWaveform::paintToolbar(juce::Graphics& g, juce::Rectangle<int> area) const
{
    area.removeFromLeft(3 * (toolbarButtonWidth + 4) + 6);
    g.setFont(theme::font(theme::masterWaveFontHeight));

    if (renderJob != 0 || debounce.isTimerRunning())
    {
        g.setColour(theme::textDim);
        g.drawText(juce::String::fromUTF8("Updating\xe2\x80\xa6"), area.removeFromRight(70),
                   juce::Justification::centredRight, false);
    }
    if (assessment.warn)
    {
        const auto width =
            juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), assessment.text)) + 14;
        auto badge = area.removeFromRight(width).reduced(0, 2).toFloat();
        g.setColour(theme::masterWaveBadge);
        g.fillRoundedRectangle(badge, theme::cornerRadius * 2.0f);
        g.setColour(theme::masterWaveBadgeText);
        g.drawText(assessment.text, badge, juce::Justification::centred, false);
        area.removeFromRight(8);
    }
    g.setColour(theme::textDim);
    g.drawText(readout, area, juce::Justification::centredLeft, true);
}

void MasterWaveform::paintWave(juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour(theme::masterWaveBed);
    g.fillRect(area);

    const auto* shown = getShownVersion();
    if (shown == nullptr)
    {
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::loudnessSmallFontHeight));
        g.drawText(renderJob != 0 || debounce.isTimerRunning()
                       ? juce::String::fromUTF8("Rendering the master preview\xe2\x80\xa6")
                   : renderError.isNotEmpty() ? "Couldn't render the master preview: " + renderError
                   : engine.getPlaybackAudio().snapshot == nullptr
                       ? juce::String("Add a track in Studio to see the master's waveform.")
                       : juce::String::fromUTF8("Preparing the master preview\xe2\x80\xa6"),
                   area, juce::Justification::centred, false);
        return;
    }

    const auto centre = static_cast<float>(area.getCentreY());
    const auto half = static_cast<float>(area.getHeight()) * 0.5f - 1.0f;
    const auto left = static_cast<float>(area.getX());
    const auto right = static_cast<float>(area.getRight());

    // Reference lines: zero, 0 dBFS and the limiter's ceiling.
    g.setColour(theme::masterWaveCentre);
    g.drawHorizontalLine(juce::roundToInt(centre), left, right);
    g.setColour(theme::masterWaveFullScale);
    g.drawHorizontalLine(juce::roundToInt(yFor(1.0f, centre, half)), left, right);
    g.drawHorizontalLine(juce::roundToInt(yFor(-1.0f, centre, half)), left, right);

    const bool ghost = overlay && !showingOriginal() && preview->hasChain;
    if (ghost)
        paintVersion(g, area, *preview->original, Style::ghost);
    paintVersion(g, area, *shown, Style::normal);

    if (preview->ceilingDb.has_value())
    {
        g.setColour(theme::masterWaveCeiling);
        const float dashes[] = {4.0f, 3.0f};
        for (const auto sign : {1.0f, -1.0f})
        {
            const auto y = yFor(sign * ceilingGain, centre, half);
            g.drawDashedLine(juce::Line<float>(left, y, right, y), dashes, 2, 1.0f);
        }
    }

    // Which version this is.
    g.setFont(theme::font(theme::loudnessLabelFontHeight, true).withExtraKerningFactor(0.08f));
    g.setColour(showingOriginal() ? theme::abOriginal : theme::abMastered);
    g.drawText(showingOriginal() ? "ORIGINAL" : (ghost ? "MASTERED OVER ORIGINAL" : "MASTERED"),
               area.reduced(6, 4).removeFromTop(14), juce::Justification::topLeft, false);

    const auto playhead = getPlayheadSample();
    if (playhead >= viewStart && playhead <= viewStart + viewLength)
    {
        g.setColour(theme::masterWavePlayhead);
        g.drawVerticalLine(juce::roundToInt(xForSample(playhead, area)), static_cast<float>(area.getY()),
                           static_cast<float>(area.getBottom()));
    }
}

void MasterWaveform::paintVersion(juce::Graphics& g, juce::Rectangle<int> area,
                                  const engine::MasterPreviewVersion& version, Style style) const
{
    const auto& peaks = version.peaks;
    if (area.getWidth() <= 0 || viewLength <= 0.0)
        return;
    const auto original = showingOriginal(); // the ghost has its own colour
    const auto peakColour = original ? theme::masterWaveOriginalPeak : theme::masterWaveMasteredPeak;
    const auto rmsColour = original ? theme::masterWaveOriginalRms : theme::masterWaveMasteredRms;
    const auto useBands = bandColours && style == Style::normal && !version.bands.bins.empty();
    const auto rate = peaks.getSampleRate() > 0.0 ? peaks.getSampleRate() : 44100.0;
    const auto samplesPerPixel = viewLength / static_cast<double>(area.getWidth());

    const auto colouredColumn = [&](float x0, float x1, juce::int64 s0, juce::int64 s1, const Bucket& b)
    {
        auto peak = peakColour, rms = rmsColour;
        if (useBands)
        {
            const auto bin = version.bands.summarise(static_cast<double>(s0) / rate, static_cast<double>(s1) / rate);
            peak = bandColour(bin, theme::overviewPeakBrightness);
            rms = bandColour(bin, 1.0f);
        }
        paintColumn(g, area, x0, x1, b, peak, rms, style);
    };

    const auto bucketSize = static_cast<double>(engine::WaveformPeaks::samplesPerBucket);
    if (samplesPerPixel >= bucketSize)
    {
        // A column per pixel, each from the real extremes of the samples under it.
        for (int x = 0; x < area.getWidth(); ++x)
        {
            const auto s0 = static_cast<juce::int64>(viewStart + static_cast<double>(x) * samplesPerPixel);
            const auto s1 = static_cast<juce::int64>(viewStart + static_cast<double>(x + 1) * samplesPerPixel);
            const auto px = static_cast<float>(area.getX() + x);
            colouredColumn(px, px + 1.0f, s0, s1, peaks.summarise(s0, s1));
        }
        return;
    }

    // Deep zoom: each 64-sample bucket as a block several pixels wide, never interpolated.
    const auto first = static_cast<juce::int64>(viewStart / bucketSize);
    const auto last =
        juce::jmin(peaks.getNumBuckets(0) - 1, static_cast<juce::int64>((viewStart + viewLength) / bucketSize));
    for (auto i = first; i <= last; ++i)
    {
        const auto s0 = i * engine::WaveformPeaks::samplesPerBucket;
        const auto s1 = s0 + engine::WaveformPeaks::samplesPerBucket;
        const auto x0 = juce::jmax(static_cast<float>(area.getX()), xForSample(static_cast<double>(s0), area));
        const auto x1 = juce::jmin(static_cast<float>(area.getRight()), xForSample(static_cast<double>(s1), area));
        if (x1 > x0)
            colouredColumn(x0, x1, s0, s1, peaks.getBucket(0, i));
    }
}

void MasterWaveform::paintColumn(juce::Graphics& g, juce::Rectangle<int> area, float x0, float x1, const Bucket& b,
                                 juce::Colour peak, juce::Colour rms, Style style) const
{
    const auto centre = static_cast<float>(area.getCentreY());
    const auto half = static_cast<float>(area.getHeight()) * 0.5f - 1.0f;
    const auto width = x1 - x0;
    const auto fill = [&](float yTop, float yBottom)
    {
        if (yBottom - yTop < 1.0f)
        {
            const auto mid = (yTop + yBottom) * 0.5f;
            yTop = mid - 0.5f;
            yBottom = mid + 0.5f;
        }
        g.fillRect(x0, yTop, width, yBottom - yTop);
    };

    const auto top = yFor(b.max, centre, half);
    const auto bottom = yFor(b.min, centre, half);
    if (style == Style::ghost)
    {
        g.setColour(theme::masterWaveGhost);
        fill(top, bottom);
        return;
    }

    g.setColour(peak);
    fill(top, bottom);

    // The RMS body, inside the peaks.
    if (b.rms > 0.0f)
    {
        g.setColour(rms);
        fill(juce::jmax(top, yFor(b.rms, centre, half)), juce::jmin(bottom, yFor(-b.rms, centre, half)));
    }

    // At or over the ceiling: red, from the ceiling out to the peak.
    const auto threshold = ceilingGain * overHeadroom;
    g.setColour(theme::masterWaveOver);
    if (b.max >= threshold)
        fill(top, yFor(ceilingGain, centre, half));
    if (b.min <= -threshold)
        fill(yFor(-ceilingGain, centre, half), bottom);
}

void MasterWaveform::paintReduction(juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour(theme::masterWaveGrBed);
    g.fillRect(area);
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::loudnessLabelFontHeight));
    g.drawText("GR", area.withWidth(24).reduced(4, 0), juce::Justification::centredLeft, false);

    if (preview == nullptr || preview->isEmpty() || preview->mastered == nullptr || !preview->hasChain ||
        viewLength <= 0.0 || area.getWidth() <= 0)
        return;

    const auto& peaks = preview->mastered->peaks;
    const auto samplesPerPixel = viewLength / static_cast<double>(area.getWidth());
    const auto height = static_cast<float>(area.getHeight());
    const auto y = static_cast<float>(area.getY());
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const auto s0 = static_cast<juce::int64>(viewStart + static_cast<double>(x) * samplesPerPixel);
        const auto s1 = static_cast<juce::int64>(viewStart + static_cast<double>(x + 1) * samplesPerPixel);
        const auto reduction = peaks.summarise(s0, s1).reductionDb;
        if (reduction <= 0.0f)
            continue;
        const auto px = static_cast<float>(area.getX() + x);
        if (reduction > theme::masterWaveHeavyGrDb)
        {
            g.setColour(theme::masterWaveGrHeavy);
            g.fillRect(px, y, 1.0f, height);
        }
        g.setColour(theme::gainReduction);
        g.fillRect(px, y, 1.0f, juce::jmin(1.0f, reduction / theme::masterWaveGrScaleDb) * height);
    }

    const auto playhead = getPlayheadSample();
    if (playhead >= viewStart && playhead <= viewStart + viewLength)
    {
        g.setColour(theme::masterWavePlayhead.withAlpha(0.6f));
        g.drawVerticalLine(juce::roundToInt(xForSample(playhead, area)), y, y + height);
    }
}

void MasterWaveform::paintOverview(juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour(theme::masterWaveBed);
    g.fillRect(area);
    const auto* shown = getShownVersion();
    const auto total = getTotalSamples();
    if (shown == nullptr || total <= 0.0 || area.getWidth() <= 0)
        return;

    const auto centre = static_cast<float>(area.getCentreY());
    const auto half = static_cast<float>(area.getHeight()) * 0.5f - 1.0f;
    const auto samplesPerPixel = total / static_cast<double>(area.getWidth());
    const auto original = showingOriginal();
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const auto b = shown->peaks.summarise(static_cast<juce::int64>(static_cast<double>(x) * samplesPerPixel),
                                              static_cast<juce::int64>(static_cast<double>(x + 1) * samplesPerPixel));
        const auto px = static_cast<float>(area.getX() + x);
        const auto top = centre - juce::jmin(1.0f, b.max / amplitudeTop) * half;
        const auto bottom = centre - juce::jmax(-1.0f, b.min / amplitudeTop) * half;
        g.setColour(original ? theme::masterWaveOriginalPeak : theme::masterWaveMasteredPeak);
        g.fillRect(px, top, 1.0f, juce::jmax(1.0f, bottom - top));
    }

    // The visible range.
    const auto x0 =
        static_cast<float>(area.getX()) + static_cast<float>(viewStart / total) * static_cast<float>(area.getWidth());
    const auto w = static_cast<float>(viewLength / total) * static_cast<float>(area.getWidth());
    const auto box = juce::Rectangle<float>(x0, static_cast<float>(area.getY()), juce::jmax(2.0f, w),
                                            static_cast<float>(area.getHeight()));
    g.setColour(theme::overviewViewBoxFill);
    g.fillRect(box);
    g.setColour(theme::overviewViewBox);
    g.drawRect(box, 1.0f);

    const auto playhead = getPlayheadSample();
    if (playhead >= 0.0)
    {
        g.setColour(theme::masterWavePlayhead);
        const auto px = static_cast<float>(area.getX()) +
                        static_cast<float>(playhead / total) * static_cast<float>(area.getWidth());
        g.drawVerticalLine(juce::roundToInt(px), static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
    }
}

} // namespace gedit::ui
