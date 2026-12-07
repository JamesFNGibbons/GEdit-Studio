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

#include "UI/Overview/OverviewStrip.h"

#include "Engine/AudioEngine.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

namespace
{
/** RMS is drawn scaled up by this (a full-scale sine's RMS is 0.71 of its peak; loud music's is
    nearer 0.3), so the body fills a good part of the peak outline. */
constexpr float rmsScale = 1.4f;

const dsp::analysis::BandWaveform::ColourMapping& colourMapping()
{
    static const dsp::analysis::BandWaveform::ColourMapping mapping{
        theme::overviewLowWeight, theme::overviewMidWeight, theme::overviewHighWeight, theme::overviewColourContrast};
    return mapping;
}

/** The additive blend of the three band colours for a bin (each channel clipped at full). */
juce::Colour bandColour(const dsp::analysis::BandWaveform::Bin& bin, float brightness = 1.0f)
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

juce::Colour gridColour(OverviewLayout::Line line)
{
    switch (line)
    {
        case OverviewLayout::Line::beat: return theme::overviewGridBeat;
        case OverviewLayout::Line::bar: return theme::overviewGridBar;
        case OverviewLayout::Line::phrase4: return theme::overviewGridPhrase4;
        case OverviewLayout::Line::phrase8: return theme::overviewGridPhrase8;
        case OverviewLayout::Line::phrase16: return theme::overviewGridPhrase16;
        case OverviewLayout::Line::none: break;
    }
    return juce::Colours::transparentBlack;
}
} // namespace

OverviewStrip::OverviewStrip(model::Edit& e, model::EditorState& state, engine::AudioEngine& eng)
    : edit(e),
      editorState(state),
      engine(eng)
{
    setOpaque(true);
    setTooltip("Overview of the whole mix, coloured by frequency: red lows, green mids, blue highs. "
               "It is the rendered audio, so it shows whether the edit is in time. Click or drag to move the "
               "playhead (Cmd: off the grid); drag the box to scroll the arrangement; scroll or pinch to zoom the "
               "arrangement. Right-click to show the whole mix or follow the arrangement's zoom. Drag the bar "
               "below it to change its height.");
    edit.addListener(this);
    scheduleRender();
    startTimerHz(30);
}

OverviewStrip::~OverviewStrip()
{
    edit.removeListener(this);
    jobs.cancelAll();
    detailJobs.cancelAll();
}

bool OverviewStrip::isRendering() const { return debounce.isTimerRunning() || renderJob != 0; }
bool OverviewStrip::isRenderingDetail() const { return detailDebounce.isTimerRunning() || detailJob != 0; }

// --- rendering -------------------------------------------------------------------------------
void OverviewStrip::editChanged() { scheduleRender(); }

void OverviewStrip::scheduleRender()
{
    if (!isVisible())
    {
        renderPending = true;
        return;
    }
    debounce.startTimer(debounceMs);
}

void OverviewStrip::visibilityChanged()
{
    if (isVisible() && renderPending)
    {
        renderPending = false;
        scheduleRender();
    }
}

void OverviewStrip::startRender()
{
    debounce.stopTimer();
    if (renderJob != 0)
        jobs.cancel(renderJob); // stale: its completion is ignored

    // The engine has already published this change (it hears of edits before the debounce ends),
    // so this is exactly what playback is playing.
    auto playback = engine.getPlaybackAudio();
    engine::OverviewRequest request;
    request.snapshot = std::move(playback.snapshot);
    request.audio = std::move(playback.audio);

    auto job = std::make_unique<engine::OverviewRenderJob>(std::move(request));
    auto slot = job->getResultSlot();
    auto partialSlot = job->getPartialSlot();
    const auto thisGeneration = ++generation;
    const bool streamPartials = current == nullptr || current->waveform.bins.empty() || currentIsPartial;
    renderJob = jobs.add(
        std::move(job),
        [this, slot, thisGeneration](const juce::Result& result)
        {
            if (thisGeneration != generation)
                return; // superseded by a newer render
            renderJob = 0;
            if (result.wasOk() && *slot != nullptr)
                setResult(*slot);
        },
        [this, partialSlot, thisGeneration, streamPartials](double, const juce::String&)
        {
            // Fill the picture in from the left while the mix renders, instead of leaving it blank.
            if (!streamPartials || thisGeneration != generation || renderJob == 0)
                return;
            if (auto soFar = partialSlot->take())
                setResult(std::move(soFar), true);
        });

    // The deep-zoom samples are re-rendered for the same change (much faster, on their own worker).
    ++editGeneration;
    requestDetail(true);
}

// --- deep zoom -------------------------------------------------------------------------------
std::pair<double, double> OverviewStrip::getShownSeconds() const
{
    const auto layout = getLayout();
    const auto spb = getSecondsPerBeat();
    return {layout.getShownStart() * spb, (layout.getShownStart() + layout.getShownBeats()) * spb};
}

bool OverviewStrip::wantsDetail() const
{
    const auto layout = getLayout();
    if (layout.isEmpty())
        return false;
    const auto binSeconds = current != nullptr && current->waveform.binSeconds > 0.0
                                ? current->waveform.binSeconds
                                : engine::OverviewRequest{}.binSeconds;
    const auto scale = imageScale > 0.0f ? imageScale : 1.0f;
    const auto mapping = OverviewSampleMapping::fromLayout(
        layout, getSecondsPerBeat(), juce::roundToInt(static_cast<float>(getWidth()) * scale), 44100.0);
    return mapping.styleFor(binSeconds) != OverviewSampleMapping::Style::bins;
}

void OverviewStrip::requestDetail(bool now)
{
    if (!isVisible() || !wantsDetail())
        return;

    const auto [start, end] = getShownSeconds();
    const auto covers = [&](double from, double to) { return from <= start && end <= to; };
    if (detail != nullptr && detailEditGeneration == editGeneration &&
        covers(detail->coveredStartSeconds, detail->coveredEndSeconds))
        return; // already rendered
    if (detailJob != 0 && pendingDetailEditGeneration == editGeneration &&
        covers(pendingDetailRange.first, pendingDetailRange.second))
        return; // on its way

    if (now)
        startDetailRender();
    else
        detailDebounce.startTimer(detailDebounceMs);
}

void OverviewStrip::startDetailRender()
{
    detailDebounce.stopTimer();
    if (!wantsDetail())
        return;
    if (detailJob != 0)
        detailJobs.cancel(detailJob); // stale: its completion is ignored

    // The view plus a view's width either side, so scrolling a little needs no new render.
    const auto [start, end] = getShownSeconds();
    const auto margin = end - start;
    pendingDetailRange = {juce::jmax(0.0, start - margin), end + margin};
    pendingDetailEditGeneration = editGeneration;

    auto playback = engine.getPlaybackAudio();
    engine::OverviewDetailRequest request;
    request.mix.snapshot = std::move(playback.snapshot);
    request.mix.audio = std::move(playback.audio);
    if (current != nullptr && current->waveform.binSeconds > 0.0)
        request.mix.binSeconds = current->waveform.binSeconds; // so the colours match the bins
    request.startSeconds = pendingDetailRange.first;
    request.endSeconds = pendingDetailRange.second;

    auto job = std::make_unique<engine::OverviewDetailJob>(std::move(request));
    auto slot = job->getResultSlot();
    const auto thisGeneration = ++detailGeneration;
    const auto forEdit = editGeneration;
    detailJob = detailJobs.add(std::move(job),
                               [this, slot, thisGeneration, forEdit](const juce::Result& result)
                               {
                                   if (thisGeneration != detailGeneration)
                                       return; // superseded
                                   detailJob = 0;
                                   if (result.wasOk() && *slot != nullptr)
                                   {
                                       detailEditGeneration = forEdit;
                                       setDetail(*slot);
                                   }
                                   requestDetail(false); // the view may have moved on meanwhile
                               });
}

void OverviewStrip::setDetail(std::shared_ptr<const engine::OverviewDetail> newDetail)
{
    // Fade from the picture on screen to the new one, so nothing jumps when the samples arrive.
    const auto old = image;
    detail = std::move(newDetail);
    rebuildImage();
    if (old.isValid() && image.isValid() && old.getBounds() == image.getBounds())
    {
        fadingOut = old;
        fadeStartMs = juce::Time::getMillisecondCounterHiRes();
    }
    repaint();
}

void OverviewStrip::setResult(std::shared_ptr<const engine::OverviewResult> result, bool partial)
{
    current = std::move(result);
    currentIsPartial = partial;
    rebuildImage();
    repaint();
}

double OverviewStrip::getSecondsPerBeat() const
{
    if (current != nullptr && current->snapshot != nullptr && current->snapshot->secondsPerBeat > 0.0)
        return current->snapshot->secondsPerBeat;
    return edit.secondsPerBeat();
}

OverviewLayout OverviewStrip::getLayout() const
{
    OverviewLayout layout;
    layout.width = getWidth();
    if (current != nullptr && current->snapshot != nullptr && current->snapshot->secondsPerBeat > 0.0)
    {
        const auto& snapshot = *current->snapshot;
        layout.beatsPerBar = snapshot.beatsPerBar;
        layout.totalBeats =
            OverviewLayout::totalBeatsFor(snapshot.getEndSeconds() / snapshot.secondsPerBeat, snapshot.beatsPerBar);
    }
    else
    {
        layout.beatsPerBar = edit.getBeatGrid().getBeatsPerBar();
        layout.totalBeats = OverviewLayout::totalBeatsFor(edit.getLengthBeats(), layout.beatsPerBar);
    }
    if (followsView && visibleRange.has_value() && visibleRange->length() > 0.0)
    {
        layout.viewStart = visibleRange->start;
        layout.viewLength = visibleRange->length();
    }
    return layout;
}

void OverviewStrip::rebuildImage()
{
    if (imageScale <= 0.0f)
        imageScale = juce::jmax(1.0f, static_cast<float>(juce::Component::getApproximateScaleFactorForComponent(this)));
    const auto scale = imageScale;
    const auto pw = juce::roundToInt(static_cast<float>(getWidth()) * scale);
    const auto ph = juce::roundToInt(static_cast<float>(getHeight()) * scale);
    if (pw <= 0 || ph <= 0)
    {
        image = {};
        return;
    }

    image = juce::Image(juce::Image::RGB, pw, ph, false);
    const auto layout = getLayout();
    const auto centre = static_cast<float>(ph) * 0.5f;
    {
        juce::Graphics g(image);
        g.fillAll(theme::overviewBackground);
        g.setColour(theme::overviewCentreLine);
        g.fillRect(0.0f, centre - 0.5f * scale, static_cast<float>(pw), scale);
    }

    if (current != nullptr && !current->waveform.bins.empty() && !layout.isEmpty())
    {
        const auto& wave = current->waveform;
        // Everything is on the same absolute scale: 0 dBFS reaches the top and bottom (less a pixel).
        const auto maxHalf = centre - scale;

        // Zoomed in past the bins, the rendered samples are drawn wherever they cover the view.
        auto mapping = OverviewSampleMapping::fromLayout(layout, getSecondsPerBeat(), pw, current->sampleRate);
        auto style = OverviewSampleMapping::Style::bins;
        if (detail != nullptr && detail->audio.getNumSamples() > 0 && detail->sampleRate > 0.0)
        {
            mapping.sampleRate = detail->sampleRate;
            style = mapping.styleFor(wave.binSeconds);
        }
        // A line through the samples needs them across the whole view (and one either side).
        const bool drawLine = style == OverviewSampleMapping::Style::line &&
                              mapping.firstSampleAt(0.0) - 1 >= detail->startSample &&
                              mapping.firstSampleAt(static_cast<double>(pw)) + 1 < detail->getEndSample();

        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readWrite);
        // Fills column x from y0 down to y1 (fractional). Rows only partly covered are blended by
        // their coverage, so the ends are smooth without blurring anything sideways. Rows within
        // `body` of the centre get `colour`, the rest the dimmer peak colour.
        const auto fillColumn = [&](int x, float y0, float y1, float body, juce::Colour colour)
        {
            const auto peakColour = colour.withMultipliedBrightness(theme::overviewPeakBrightness);
            const auto height = static_cast<float>(ph);
            y0 = juce::jlimit(0.0f, height, y0);
            y1 = juce::jlimit(0.0f, height, y1);
            if (y1 - y0 < 1.0f) // at least a pixel tall, centred on the span
            {
                y0 = juce::jlimit(0.0f, height - 1.0f, (y0 + y1) * 0.5f - 0.5f);
                y1 = y0 + 1.0f;
            }
            const auto top = static_cast<int>(std::floor(y0));
            const auto bottom = juce::jmin(ph - 1, static_cast<int>(std::ceil(y1)) - 1);
            for (int y = top; y <= bottom; ++y)
            {
                const auto rowTop = static_cast<float>(y);
                const auto coverage = juce::jmin(y1, rowTop + 1.0f) - juce::jmax(y0, rowTop);
                const auto c = std::abs(rowTop + 0.5f - centre) <= body ? colour : peakColour;
                pixels.setPixelColour(x, y,
                                      coverage >= 0.999f ? c
                                                         : pixels.getPixelColour(x, y).interpolatedWith(
                                                               c, juce::jlimit(0.0f, 1.0f, coverage)));
            }
        };

        for (int x = 0; x < pw && !drawLine; ++x)
        {
            const auto t0 = mapping.startSeconds + x * mapping.secondsPerPixel;
            const auto t1 = t0 + mapping.secondsPerPixel;

            if (style != OverviewSampleMapping::Style::bins)
            {
                const auto span = mapping.columnSpan(detail->audio.getReadPointer(0), detail->audio.getReadPointer(1),
                                                     detail->startSample, detail->audio.getNumSamples(), x);
                if (span.has_value())
                {
                    // The samples' true extent over both channels; colour and RMS body from the
                    // band analysis at that moment.
                    const auto bands = OverviewSampleMapping::bandsAt(
                        detail->bands, (t0 + t1) * 0.5 - static_cast<double>(detail->startSample) / detail->sampleRate);
                    const auto body = juce::jmin(1.0f, bands.getRms() * rmsScale) * maxHalf;
                    fillColumn(x, centre - juce::jlimit(-1.0f, 1.0f, span->high) * maxHalf,
                               centre - juce::jlimit(-1.0f, 1.0f, span->low) * maxHalf, body, bandColour(bands));
                    continue;
                }
            }

            const auto bin = wave.summarise(t0, t1);
            const auto half = juce::jmin(1.0f, bin.peak) * maxHalf;
            if (half <= 0.0f)
                continue;

            // The RMS body in full colour, the peaks around it dimmer, so kicks and drops stand out
            // even in a loud master whose peaks are nearly flat.
            const auto body = juce::jmin(half, bin.getRms() * rmsScale * maxHalf);
            fillColumn(x, std::floor(centre - half), std::ceil(centre + half), body, bandColour(bin));
        }

        if (drawLine)
        {
            juce::Graphics g(image);
            drawSampleLines(g, mapping, centre, maxHalf);
        }
    }

    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(scale));
    drawGrid(g, layout, static_cast<float>(getHeight()));
}

void OverviewStrip::drawSampleLines(juce::Graphics& g, const OverviewSampleMapping& mapping, float centre,
                                    float maxHalf) const
{
    const auto first = mapping.firstSampleAt(0.0) - 1;
    const auto last = mapping.firstSampleAt(static_cast<double>(image.getWidth())) + 1;
    const auto detailStartSeconds = static_cast<double>(detail->startSample) / mapping.sampleRate;
    const auto thickness = juce::jmax(1.0f, imageScale * 0.75f);
    const auto yOf = [&](float v) { return centre - juce::jlimit(-1.0f, 1.0f, v) * maxHalf; };
    const auto xOf = [&](juce::int64 s) { return static_cast<float>(mapping.sampleToX(s)); };
    const auto colourAt = [&](juce::int64 s)
    {
        return bandColour(OverviewSampleMapping::bandsAt(detail->bands, static_cast<double>(s) / mapping.sampleRate -
                                                                            detailStartSeconds));
    };

    // Right first, then left over it: where the channels differ both lines show; where they agree
    // they are one line. Each segment joins two samples at their exact positions, nothing smoothed.
    for (const int channel : {1, 0})
    {
        const auto* data = detail->audio.getReadPointer(channel);
        const auto value = [&](juce::int64 s) { return data[s - detail->startSample]; };
        const auto brightness = channel == 1 ? theme::overviewRightLineBrightness : 1.0f;
        for (auto s = first; s < last; ++s)
        {
            g.setColour(colourAt(s).withMultipliedBrightness(brightness));
            g.drawLine(xOf(s), yOf(value(s)), xOf(s + 1), yOf(value(s + 1)), thickness);
        }
        if (mapping.showsSampleDots())
        {
            const auto r = thickness * 1.6f;
            for (auto s = first; s <= last; ++s)
            {
                g.setColour(colourAt(s).withMultipliedBrightness(brightness));
                g.fillEllipse(xOf(s) - r, yOf(value(s)) - r, 2.0f * r, 2.0f * r);
            }
        }
    }
}

void OverviewStrip::drawGrid(juce::Graphics& g, const OverviewLayout& layout, float height) const
{
    if (layout.isEmpty())
        return;

    const auto beatsPerBar = juce::jmax(1, layout.beatsPerBar);
    const auto step = layout.showsBeats() ? 1 : juce::jmax(1, layout.getBarStep()) * beatsPerBar;
    const auto total = static_cast<juce::int64>(std::floor(layout.totalBeats + 1.0e-9));

    // Bar numbers: on phrase lines when showing everything, on any bar when zoomed in; as far
    // apart as needed to fit.
    int barsPerLabel = layout.isZoomed() ? 1 : 16;
    while (layout.getPixelsPerBeat() * beatsPerBar * barsPerLabel < 30.0 && barsPerLabel < (1 << 24))
        barsPerLabel *= 2;

    g.setFont(theme::font(10.0f));
    const auto first = static_cast<juce::int64>(std::floor(layout.getShownStart() / step)) * step;
    const auto last =
        juce::jmin(total, static_cast<juce::int64>(std::ceil(layout.getShownStart() + layout.getShownBeats())) + step);
    for (auto beat = first; beat <= last; beat += step)
    {
        const auto line = layout.visibleLineAt(beat);
        if (line == OverviewLayout::Line::none)
            continue;
        const auto x = static_cast<float>(layout.beatToX(static_cast<double>(beat)));
        g.setColour(gridColour(line));
        const auto lineWidth = line == OverviewLayout::Line::phrase16 ? theme::overviewPhrase16LineWidth : 1.0f;
        g.fillRect(x, 0.0f, lineWidth, height);

        const auto bar = beat / beatsPerBar;
        if (beat % beatsPerBar == 0 && bar % barsPerLabel == 0 && beat < total)
        {
            g.setColour(theme::overviewGridLabel);
            g.drawText(juce::String(bar + 1), juce::Rectangle<float>(x + 3.0f, 1.0f, 40.0f, 11.0f),
                       juce::Justification::centredLeft, false);
        }
    }
}

// --- painting --------------------------------------------------------------------------------
juce::Rectangle<float> OverviewStrip::getViewBox() const
{
    if (followsView || !visibleRange.has_value())
        return {};
    const auto layout = getLayout();
    if (layout.isEmpty())
        return {};
    const auto x0 = static_cast<float>(layout.beatToX(visibleRange->start));
    const auto x1 = static_cast<float>(layout.beatToX(visibleRange->end));
    const auto box = juce::Rectangle<float>(x0, 0.0f, juce::jmax(2.0f, x1 - x0), static_cast<float>(getHeight()))
                         .getIntersection(getLocalBounds().toFloat());
    // Showing everything anyway: no box.
    return box.getWidth() >= static_cast<float>(getWidth()) - 1.0f ? juce::Rectangle<float>() : box;
}

void OverviewStrip::setFollowsView(bool shouldFollow)
{
    if (followsView == shouldFollow)
        return;
    followsView = shouldFollow;
    rebuildImage();
    repaint();
    requestDetail(false);
}

void OverviewStrip::paint(juce::Graphics& g)
{
    // Build the image for the physical pixels this is drawn to (e.g. 2 per point on Retina) and draw
    // it 1:1, never resampled, so the columns stay crisp.
    const auto physicalScale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (std::abs(physicalScale - imageScale) > 0.01f)
    {
        imageScale = physicalScale;
        fadingOut = {};
        rebuildImage();
        requestDetail(false);
    }

    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    if (image.isValid())
        g.drawImage(image, getLocalBounds().toFloat());
    else
        g.fillAll(theme::overviewBackground);

    if (fadingOut.isValid())
    {
        const auto progress = (juce::Time::getMillisecondCounterHiRes() - fadeStartMs) / fadeMs;
        if (progress < 1.0)
        {
            g.setOpacity(static_cast<float>(1.0 - progress));
            g.drawImage(fadingOut, getLocalBounds().toFloat());
            g.setOpacity(1.0f);
        }
    }

    const auto layout = getLayout();
    if (current != nullptr && current->waveform.bins.empty() && !isRendering())
    {
        g.setColour(theme::overviewEmptyText);
        g.setFont(theme::font(12.0f));
        g.drawText("The overview shows the rendered mix once there is audio in the arrangement", getLocalBounds(),
                   juce::Justification::centred, true);
    }

    // In whole-mix mode, what the arrangement has in view.
    if (const auto box = getViewBox(); !box.isEmpty())
    {
        g.setColour(theme::overviewViewBoxFill);
        g.fillRect(box);
        g.setColour(theme::overviewViewBox);
        g.drawRect(box, 1.0f);
    }

    if (!layout.isEmpty())
    {
        g.setColour(theme::playhead);
        g.fillRect(static_cast<float>(layout.beatToX(playheadBeats)) - 0.5f, 0.0f, 1.5f,
                   static_cast<float>(getHeight()));
    }
}

void OverviewStrip::resized()
{
    fadingOut = {};
    rebuildImage();
    requestDetail(false);
}

// --- state polling ---------------------------------------------------------------------------
void OverviewStrip::timerCallback()
{
    // The arrangement normally tells us through viewChanged(); this catches anything else.
    viewChanged();

    if (fadingOut.isValid())
    {
        if (juce::Time::getMillisecondCounterHiRes() - fadeStartMs >= fadeMs)
            fadingOut = {};
        repaint();
    }

    const auto layout = getLayout();
    const auto position = engine.getPositionBeats();
    const auto oldX = static_cast<float>(layout.beatToX(playheadBeats));
    const auto newX = static_cast<float>(layout.beatToX(position));
    playheadBeats = position;
    if (std::abs(newX - oldX) >= 0.25f)
    {
        repaint(juce::Rectangle<float>(oldX - 2.0f, 0.0f, 4.0f, static_cast<float>(getHeight())).toNearestIntEdges());
        repaint(juce::Rectangle<float>(newX - 2.0f, 0.0f, 4.0f, static_cast<float>(getHeight())).toNearestIntEdges());
    }
}

void OverviewStrip::viewChanged()
{
    const auto range = getVisibleRange ? getVisibleRange() : std::nullopt;
    if (range == visibleRange)
        return;
    const auto oldBox = getViewBox();
    visibleRange = range;
    if (followsView)
    {
        fadingOut = {}; // a fade only covers new samples arriving, not scrolling
        rebuildImage();
        repaint();
        requestDetail(false);
    }
    else
    {
        repaint(oldBox.getUnion(getViewBox()).toNearestIntEdges().expanded(2));
    }
}

// --- mouse -----------------------------------------------------------------------------------
void OverviewStrip::mouseMove(const juce::MouseEvent& e)
{
    const auto box = getViewBox();
    setMouseCursor(!box.isEmpty() && box.contains(e.position) ? juce::MouseCursor::DraggingHandCursor
                                                              : juce::MouseCursor::NormalCursor);
}

void OverviewStrip::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showModeMenu();
        return;
    }
    const auto box = getViewBox();
    if (!box.isEmpty() && box.contains(e.position) && visibleRange.has_value())
    {
        drag = Drag::viewBox;
        grabOffsetBeats = getLayout().xToBeat(e.position.x) - visibleRange->start;
        return;
    }
    drag = Drag::seek;
    seekTo(e.position.x, e.mods);
}

void OverviewStrip::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == Drag::viewBox)
    {
        if (onScrollRequested)
            onScrollRequested(juce::jmax(0.0, getLayout().xToBeat(e.position.x) - grabOffsetBeats));
    }
    else if (drag == Drag::seek)
    {
        seekTo(e.position.x, e.mods);
    }
}

void OverviewStrip::mouseUp(const juce::MouseEvent&) { drag = Drag::none; }

void OverviewStrip::showModeMenu()
{
    juce::PopupMenu menu;
    menu.addItem("Whole Mix", true, !followsView, [this] { requestMode(false); });
    menu.addItem("Follow Arrangement", true, followsView, [this] { requestMode(true); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
}

void OverviewStrip::requestMode(bool follow)
{
    if (onModeRequested)
        onModeRequested(follow);
    else
        setFollowsView(follow);
}

// Zooming and scrolling belong to the arrangement; the strip follows it.
void OverviewStrip::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (onWheel)
        onWheel(e, wheel);
}

void OverviewStrip::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    if (onMagnify)
        onMagnify(e, scaleFactor);
}

void OverviewStrip::seekTo(float x, const juce::ModifierKeys& mods)
{
    const auto layout = getLayout();
    if (layout.isEmpty())
        return;

    auto beat = layout.xToBeat(x);
    if (!mods.isCommandDown())
        beat = editorState.snap(beat);
    beat = juce::jmax(0.0, beat);

    editorState.setInsertMarkerBeats(beat);
    engine.setPositionBeats(beat);
}

} // namespace gedit::ui
