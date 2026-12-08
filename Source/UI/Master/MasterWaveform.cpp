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
constexpr float minAlpha = 0.004f;      // columns fainter than this aren't drawn
constexpr size_t arrivalsReserve = 32;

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

/** The rectangle the calibrated scale maps into: the area less a pixel top and bottom, so the +1 dBFS
    edge stays visible. */
juce::Rectangle<float> scaleAreaOf(juce::Rectangle<int> area) { return area.toFloat().reduced(0.0f, 1.0f); }

/** The ceiling of a preview as a linear gain: red is drawn from here out (0 dBFS without a limiter). */
float ceilingOf(const engine::MasterPreview& p) noexcept
{
    return p.ceilingDb.has_value() ? juce::Decibels::decibelsToGain(*p.ceilingDb) : 1.0f;
}

double nowMs() noexcept { return juce::Time::getMillisecondCounterHiRes(); }
} // namespace

MasterWaveform::MasterWaveform(model::Edit& e, engine::AudioEngine& ae)
    : edit(e),
      engine(ae),
      overlayButton("Overlay", theme::abOriginal),
      dbButton("dB", theme::accent),
      colourButton("RGB", theme::accent)
{
    setOpaque(true);
    setTooltip("The master's waveform on a calibrated scale: the edge is +1 dBFS and never moves, so a quiet track "
               "is drawn small and gain or a limiter visibly grows it. Real peaks and troughs, RMS inside, red at or "
               "over the ceiling. A re-render sweeps in from the left over the previous one (dimmed); the bar at "
               "the top right shows its progress. Scroll to zoom around the mouse, drag to scroll, click to move the "
               "playhead, double-click to see the whole track. Click or drag the strip at the bottom to move the "
               "view.");

    overlayButton.setTooltip("Overlay: show the Original as a ghost behind the Mastered, at the same scale (not "
                             "level-matched), so you can see which peaks the master flattens.");
    dbButton.setTooltip("dB: draw the amplitude on a fixed decibel scale (+1 dBFS at the edge down to -48 dBFS at the "
                        "centre), so quiet passages are easier to see. Off draws it linear, as DJ software does.");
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

    arrivals.reserve(arrivalsReserve);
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

    // A new render: anything still streaming in from the last one is dropped.
    const bool wasStreaming = stream.isStreaming();
    const auto thisGeneration = stream.begin();
    feed = job->getFeed();
    feedGeneration = thisGeneration;
    renderProgress = 0.0;
    arrivals.clear();
    fadingFrom = nullptr;

    renderJob = jobs.add(
        std::move(job),
        [this, result, thisGeneration](const juce::Result& outcome)
        {
            if (!stream.isCurrent(thisGeneration))
                return; // superseded by a newer render
            renderJob = 0;
            pollStream(); // the last partial, so the final columns fade in from where it got to
            feed = nullptr;
            const auto edge = stream.isStreaming() ? static_cast<double>(stream.getPartial()->renderedSamples) : 0.0;
            renderError = outcome.wasOk() ? juce::String() : outcome.getErrorMessage();
            if (outcome.wasOk())
            {
                fadingFrom = preview;
                setPreview(result);
                stream.finish(thisGeneration);
                addArrival(edge, getTotalSamples());
            }
            else
                stream.finish(thisGeneration);
            repaint();
        },
        [this, thisGeneration](double progress, const juce::String&)
        {
            if (!stream.isCurrent(thisGeneration))
                return;
            renderProgress = juce::jmax(renderProgress, progress);
            repaint(getToolbarArea());
        });
    if (wasStreaming)
        repaint();
    else
        repaint(getToolbarArea());
}

void MasterWaveform::setPreview(std::shared_ptr<const engine::MasterPreview> next)
{
    const auto previousTotal = getTotalSamples();
    preview = std::move(next);
    assessment = preview != nullptr ? preview->assess() : engine::OverCompression{};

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
    // At most masterWavePlayheadHz: the render streaming in, and the columns fading in.
    pollStream();
    updateFades();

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
    if (getTotalSamples() > 0.0)
    {
        const auto ox = overviewXForSample(playhead, overviewArea);
        if (std::abs(ox - lastOverviewPlayheadX) >= 1.0f)
        {
            repaint(overviewArea);
            lastOverviewPlayheadX = ox;
        }
    }
}

// --- streaming in -------------------------------------------------------------------------------
void MasterWaveform::pollStream()
{
    if (feed == nullptr)
        return;
    auto next = feed->take();
    if (next == nullptr)
        return;

    const bool first = !stream.isStreaming();
    const auto previousEdge = first ? 0.0 : static_cast<double>(stream.getPartial()->renderedSamples);
    const auto previousTotal = getTotalSamples();
    if (!stream.offerPartial(feedGeneration, std::move(next)))
        return;
    const auto& partial = *stream.getPartial();
    renderProgress = juce::jmax(renderProgress, partial.getProgress());

    if (first)
    {
        // The render's length is known from its first partial: lay the view out for it now, so nothing
        // jumps as it fills in.
        const auto total = getTotalSamples();
        if (viewLength <= 0.0 || previousTotal <= 0.0 || std::abs(total - previousTotal) > 0.25 * previousTotal)
            setView(0.0, total);
        else
            setView(viewStart, viewLength); // repaints everything: the previous render dims
    }
    addArrival(previousEdge, static_cast<double>(partial.renderedSamples));
    repaint(getToolbarArea());
}

void MasterWaveform::addArrival(double start, double end)
{
    repaintSamples(start, end);
    if (end > start)
        arrivals.push_back({start, end, nowMs()});
}

void MasterWaveform::updateFades()
{
    if (arrivals.empty())
        return;
    const auto now = nowMs();
    for (auto it = arrivals.begin(); it != arrivals.end();)
    {
        repaintSamples(it->start, it->end);
        if (now - it->timeMs >= theme::masterWaveFadeInMs)
            it = arrivals.erase(it); // this last repaint draws it fully in
        else
            ++it;
    }
    if (arrivals.empty())
        fadingFrom = nullptr;
}

void MasterWaveform::repaintSamples(double start, double end)
{
    if (viewLength > 0.0)
    {
        const auto wave = getWaveArea();
        const auto x0 = juce::jmax(wave.getX(), static_cast<int>(std::floor(xForSample(start, wave))) -
                                                    theme::masterWaveWriteHeadGlowPx - 2);
        const auto x1 = juce::jmin(wave.getRight(), static_cast<int>(std::ceil(xForSample(end, wave))) + 3);
        if (x1 > x0)
            repaint(juce::Rectangle<int>(x0, wave.getY(), x1 - x0, getReductionArea().getBottom() - wave.getY()));
    }
    const auto overview = getOverviewArea();
    if (getTotalSamples() > 0.0)
    {
        const auto x0 =
            juce::jmax(overview.getX(), static_cast<int>(std::floor(overviewXForSample(start, overview))) - 2);
        const auto x1 =
            juce::jmin(overview.getRight(), static_cast<int>(std::ceil(overviewXForSample(end, overview))) + 3);
        if (x1 > x0)
            repaint(overview.withX(x0).withWidth(x1 - x0));
    }
}

float MasterWaveform::fadeAt(double sample, double now) const noexcept
{
    for (const auto& a : arrivals)
        if (sample >= a.start && sample < a.end)
            return PreviewStream::fadeInAlpha(now - a.timeMs, theme::masterWaveFadeInMs);
    return 1.0f;
}

// --- view ---------------------------------------------------------------------------------------
bool MasterWaveform::showingOriginal() const noexcept { return bypassed; }

const engine::MasterPreviewVersion* MasterWaveform::versionOf(const engine::MasterPreview* p) const noexcept
{
    if (p == nullptr || p->original == nullptr)
        return nullptr;
    return showingOriginal() || p->mastered == nullptr ? p->original.get() : p->mastered.get();
}

const engine::MasterPreviewVersion* MasterWaveform::getShownVersion() const noexcept
{
    if (preview == nullptr || preview->isEmpty())
        return nullptr;
    return versionOf(preview.get());
}

const engine::MasterPreview* MasterWaveform::getLatest() const noexcept
{
    return stream.isStreaming() ? stream.getPartial().get() : preview.get();
}

double MasterWaveform::getTotalSamples() const noexcept
{
    if (stream.isStreaming() && stream.getPartial()->totalSamples > 0)
        return static_cast<double>(stream.getPartial()->totalSamples);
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

float MasterWaveform::overviewXForSample(double sample, juce::Rectangle<int> area) const noexcept
{
    const auto total = getTotalSamples();
    if (total <= 0.0)
        return static_cast<float>(area.getX());
    return static_cast<float>(area.getX()) + static_cast<float>(sample / total * static_cast<double>(area.getWidth()));
}

void MasterWaveform::seekTo(double sample)
{
    const auto* latest = getLatest();
    if (latest == nullptr || latest->snapshot == nullptr || latest->snapshot->secondsPerBeat <= 0.0 ||
        latest->sampleRate <= 0.0)
        return;
    const auto seconds = juce::jlimit(0.0, getTotalSamples(), sample) / latest->sampleRate;
    engine.setPositionBeats(seconds / latest->snapshot->secondsPerBeat);
    lastPlayheadX = -1.0f;
    repaint();
}

double MasterWaveform::getPlayheadSample() const noexcept
{
    const auto* latest = getLatest();
    if (latest == nullptr || latest->snapshot == nullptr || latest->sampleRate <= 0.0)
        return -1.0;
    return engine.getPositionBeats() * latest->snapshot->secondsPerBeat * latest->sampleRate;
}

void MasterWaveform::updateReadout()
{
    // From the last complete render only: the readouts change when a render completes.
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

WaveformScale::Mode MasterWaveform::getScaleMode() const noexcept
{
    return dbScale ? WaveformScale::Mode::decibels : WaveformScale::Mode::linear;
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
    area = area.removeFromBottom(theme::masterWaveGrLaneHeight);
    area.removeFromLeft(theme::masterWaveRulerWidth); // lined up with the waveform; "GR" sits in the gap
    return area;
}

juce::Rectangle<int> MasterWaveform::getRulerArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop(theme::masterWaveToolbarHeight + 2);
    area.removeFromBottom(theme::masterWaveOverviewHeight + 2 + theme::masterWaveGrLaneHeight + 2);
    return area.removeFromLeft(theme::masterWaveRulerWidth);
}

juce::Rectangle<int> MasterWaveform::getWaveArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop(theme::masterWaveToolbarHeight + 2);
    area.removeFromBottom(theme::masterWaveOverviewHeight + 2 + theme::masterWaveGrLaneHeight + 2);
    area.removeFromLeft(theme::masterWaveRulerWidth);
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
float MasterWaveform::layerAlpha(Layer layer, double sample, const Pass& pass) const noexcept
{
    if (layer == Layer::live)
        return sample < pass.edge ? fadeAt(sample, pass.nowMs) : 0.0f;
    // The previous render: dimmed ahead of the write head, and fading out under columns fading in.
    return theme::masterWaveDimAlpha * (sample >= pass.edge ? 1.0f : 1.0f - fadeAt(sample, pass.nowMs));
}

void MasterWaveform::paint(juce::Graphics& g)
{
    Pass pass;
    pass.nowMs = nowMs();
    if (stream.isStreaming())
        pass.edge = static_cast<double>(stream.getPartial()->renderedSamples);

    g.fillAll(theme::masterBackground);
    paintToolbar(g, getToolbarArea());
    paintRuler(g, getRulerArea());
    paintWave(g, getWaveArea(), pass);
    paintReduction(g, getReductionArea(), pass);
    paintOverview(g, getOverviewArea(), pass);
}

void MasterWaveform::paintToolbar(juce::Graphics& g, juce::Rectangle<int> area) const
{
    area.removeFromLeft(3 * (toolbarButtonWidth + 4) + 6);
    g.setFont(theme::font(theme::masterWaveFontHeight));

    if (renderJob != 0 || debounce.isTimerRunning())
    {
        // A thin progress bar for the render (empty while it waits for edits to settle).
        auto bar = area.removeFromRight(theme::masterWaveProgressWidth).toFloat();
        bar = bar.withSizeKeepingCentre(bar.getWidth(), theme::masterWaveProgressHeight);
        const auto radius = theme::masterWaveProgressHeight * 0.5f;
        g.setColour(theme::masterWaveProgressBed);
        g.fillRoundedRectangle(bar, radius);
        const auto done = renderJob != 0 ? static_cast<float>(juce::jlimit(0.0, 1.0, renderProgress)) : 0.0f;
        if (done > 0.0f)
        {
            g.setColour(showingOriginal() ? theme::abOriginal : theme::abMastered);
            g.fillRoundedRectangle(bar.withWidth(juce::jmax(theme::masterWaveProgressHeight, bar.getWidth() * done)),
                                   radius);
        }
        area.removeFromRight(8);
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

void MasterWaveform::paintRuler(juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour(theme::masterWaveRulerBed);
    g.fillRect(area);
    if (static_cast<float>(area.getHeight()) < 2.0f * theme::masterWaveRulerFontHeight)
        return;

    const auto mode = getScaleMode();
    const auto scale = scaleAreaOf(area); // the same rows as the waveform's
    const auto centre = scale.getCentreY();
    const auto right = static_cast<float>(area.getRight());
    const auto fontHeight = theme::masterWaveRulerFontHeight;
    g.setFont(theme::font(fontHeight));
    const auto labelArea = area.withTrimmedRight(5).toFloat();

    const auto label = [&](float y, const juce::String& text)
    {
        const auto top = juce::jlimit(labelArea.getY(), labelArea.getBottom() - fontHeight, y - fontHeight * 0.5f);
        g.setColour(theme::masterWaveRulerText);
        g.drawText(text, labelArea.withY(top).withHeight(fontHeight), juce::Justification::centredRight, false);
    };

    // A tick on both halves for each level; a label where there is room (not on the previous label,
    // nor on the centre's -inf).
    auto lastLabelY = -std::numeric_limits<float>::max();
    const auto tick = [&](float db)
    {
        const auto gain = WaveformScale::gainFor(db);
        const auto yTop = WaveformScale::yForSample(gain, scale, mode);
        const auto yBottom = WaveformScale::yForSample(-gain, scale, mode);
        g.setColour(theme::masterWaveRulerTick);
        g.drawHorizontalLine(juce::roundToInt(yTop), right - 4.0f, right);
        g.drawHorizontalLine(juce::roundToInt(yBottom), right - 4.0f, right);
        if (yTop - lastLabelY < fontHeight || centre - yTop < fontHeight)
            return;
        const auto text = juce::String(juce::roundToInt(db));
        label(yTop, text);
        label(yBottom, text);
        lastLabelY = yTop;
    };

    if (mode == WaveformScale::Mode::linear)
        for (const auto db : WaveformScale::linearTicksDb)
            tick(db);
    else
        for (auto db = 0.0f; db > WaveformScale::floorDb + 0.5f; db -= WaveformScale::decibelTickStepDb)
            tick(db);

    g.setColour(theme::masterWaveRulerTick);
    g.drawHorizontalLine(juce::roundToInt(centre), right - 4.0f, right);
    label(centre, juce::String::fromUTF8("-\xe2\x88\x9e"));
}

void MasterWaveform::paintWave(juce::Graphics& g, juce::Rectangle<int> area, const Pass& pass) const
{
    g.setColour(theme::masterWaveBed);
    g.fillRect(area);

    // The front: the render streaming in (up to its write head), else the last complete one. Behind it,
    // dimmed: the previous render (ahead of the write head, and under the columns still fading in).
    const auto* live = stream.isStreaming() ? stream.getPartial().get() : nullptr;
    const auto* complete = preview != nullptr && !preview->isEmpty() ? preview.get() : nullptr;
    const auto* front = live != nullptr ? live : complete;
    const engine::MasterPreview* backdrop = live != nullptr ? complete : fadingFrom.get();
    if (backdrop != nullptr && backdrop->isEmpty())
        backdrop = nullptr;

    if (front == nullptr)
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

    const auto mode = getScaleMode();
    const auto scale = scaleAreaOf(area);
    const auto left = static_cast<float>(area.getX());
    const auto right = static_cast<float>(area.getRight());

    // Reference lines, always at the same pixels: zero, 0 dBFS and -6 dBFS.
    g.setColour(theme::masterWaveCentre);
    g.drawHorizontalLine(juce::roundToInt(scale.getCentreY()), left, right);
    const auto halfGain = WaveformScale::gainFor(-6.0f);
    g.setColour(theme::masterWaveGrid);
    for (const auto value : {halfGain, -halfGain})
        g.drawHorizontalLine(juce::roundToInt(WaveformScale::yForSample(value, scale, mode)), left, right);
    g.setColour(theme::masterWaveFullScale);
    for (const auto value : {1.0f, -1.0f})
        g.drawHorizontalLine(juce::roundToInt(WaveformScale::yForSample(value, scale, mode)), left, right);

    // Not rendered yet: a dotted centre line.
    const auto edgeX = xForSample(pass.edge, area);
    if (live != nullptr && edgeX < right)
        paintUnrendered(g, area, juce::jmax(left, edgeX));

    if (backdrop != nullptr)
        if (const auto* version = versionOf(backdrop))
            paintVersion(g, area, *version, Style::normal, Layer::backdrop, ceilingOf(*backdrop), pass);

    const bool ghost = overlay && !showingOriginal() && front->hasChain && front->original != nullptr;
    if (ghost)
        paintVersion(g, area, *front->original, Style::ghost, Layer::live, ceilingOf(*front), pass);
    if (const auto* version = versionOf(front))
        paintVersion(g, area, *version, Style::normal, Layer::live, ceilingOf(*front), pass);

    if (front->ceilingDb.has_value())
    {
        const auto ceiling = ceilingOf(*front);
        g.setColour(theme::masterWaveCeiling);
        const float dashes[] = {4.0f, 3.0f};
        for (const auto sign : {1.0f, -1.0f})
        {
            const auto y = WaveformScale::yForSample(sign * ceiling, scale, mode);
            g.drawDashedLine(juce::Line<float>(left, y, right, y), dashes, 2, 1.0f);
        }
    }

    // Which version this is.
    g.setFont(theme::font(theme::loudnessLabelFontHeight, true).withExtraKerningFactor(0.08f));
    g.setColour(showingOriginal() ? theme::abOriginal : theme::abMastered);
    g.drawText(showingOriginal() ? "ORIGINAL" : (ghost ? "MASTERED OVER ORIGINAL" : "MASTERED"),
               area.reduced(6, 4).removeFromTop(14), juce::Justification::topLeft, false);

    if (live != nullptr && edgeX >= left && edgeX <= right)
        paintWriteHead(g, area, edgeX, theme::masterWaveWriteHeadGlowPx);

    const auto playhead = getPlayheadSample();
    if (playhead >= viewStart && playhead <= viewStart + viewLength)
    {
        g.setColour(theme::masterWavePlayhead);
        g.drawVerticalLine(juce::roundToInt(xForSample(playhead, area)), static_cast<float>(area.getY()),
                           static_cast<float>(area.getBottom()));
    }
}

void MasterWaveform::paintUnrendered(juce::Graphics& g, juce::Rectangle<int> area, float fromX) const
{
    const auto y = static_cast<float>(juce::roundToInt(scaleAreaOf(area).getCentreY()));
    const auto right = static_cast<float>(area.getRight());
    const auto clip = g.getClipBounds();
    const auto start = juce::jmax(fromX, static_cast<float>(clip.getX()) - 4.0f);
    const auto end = juce::jmin(right, static_cast<float>(clip.getRight()));
    if (end <= start)
        return;
    g.setColour(theme::masterWaveUnrendered);
    const float dashes[] = {1.0f, 3.0f};
    g.drawDashedLine(juce::Line<float>(start, y, end, y), dashes, 2, 1.0f);
}

void MasterWaveform::paintWriteHead(juce::Graphics& g, juce::Rectangle<int> area, float x, int glowPx) const
{
    const auto colour = showingOriginal() ? theme::abOriginal : theme::abMastered;
    const auto top = static_cast<float>(area.getY());
    const auto height = static_cast<float>(area.getHeight());
    if (glowPx > 0)
    {
        // A short glow fading in behind the head.
        const auto glowLeft = juce::jmax(static_cast<float>(area.getX()), x - static_cast<float>(glowPx));
        if (x > glowLeft)
        {
            g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.0f), x - static_cast<float>(glowPx), top,
                                                   colour.withAlpha(theme::masterWaveWriteHeadGlowAlpha), x, top,
                                                   false));
            g.fillRect(juce::Rectangle<float>(glowLeft, top, x - glowLeft, height));
        }
    }
    g.setColour(colour);
    const auto width = glowPx > 0 ? theme::masterWaveWriteHeadWidth : 1.0f;
    g.fillRect(juce::Rectangle<float>(x - width * 0.5f, top, width, height));
}

void MasterWaveform::paintVersion(juce::Graphics& g, juce::Rectangle<int> area,
                                  const engine::MasterPreviewVersion& version, Style style, Layer layer, float ceiling,
                                  const Pass& pass) const
{
    const auto& peaks = version.peaks;
    const auto length = static_cast<double>(peaks.getLengthInSamples());
    if (area.getWidth() <= 0 || viewLength <= 0.0 || length <= 0.0)
        return;
    const auto original = showingOriginal(); // the ghost has its own colour
    const auto peakColour = original ? theme::masterWaveOriginalPeak : theme::masterWaveMasteredPeak;
    const auto rmsColour = original ? theme::masterWaveOriginalRms : theme::masterWaveMasteredRms;
    const auto useBands = bandColours && style == Style::normal && !version.bands.bins.empty();
    const auto rate = peaks.getSampleRate() > 0.0 ? peaks.getSampleRate() : 44100.0;
    const auto samplesPerPixel = viewLength / static_cast<double>(area.getWidth());
    // The live layer stops at the write head; neither goes past the end of what this version holds.
    const auto end = layer == Layer::live ? juce::jmin(length, pass.edge) : length;

    // Only the columns being repainted.
    const auto clip = g.getClipBounds();
    const auto clipLeft = static_cast<float>(clip.getX());
    const auto clipRight = static_cast<float>(clip.getRight());

    const auto colouredColumn = [&](float x0, float x1, juce::int64 s0, juce::int64 s1, const Bucket& b, float alpha)
    {
        auto peak = peakColour, rms = rmsColour;
        if (useBands)
        {
            const auto bin = version.bands.summarise(static_cast<double>(s0) / rate, static_cast<double>(s1) / rate);
            peak = bandColour(bin, theme::overviewPeakBrightness);
            rms = bandColour(bin, 1.0f);
        }
        paintColumn(g, area, x0, x1, b, peak, rms, style, ceiling, alpha);
    };

    const auto bucketSize = static_cast<double>(engine::WaveformPeaks::samplesPerBucket);
    if (samplesPerPixel >= bucketSize)
    {
        // A column per pixel, each from the real extremes of the samples under it.
        const auto firstX = juce::jmax(0, clip.getX() - area.getX());
        const auto lastX = juce::jmin(area.getWidth(), clip.getRight() - area.getX());
        for (int x = firstX; x < lastX; ++x)
        {
            const auto from = viewStart + static_cast<double>(x) * samplesPerPixel;
            if (from >= end)
                break;
            const auto alpha = layerAlpha(layer, from, pass);
            if (alpha < minAlpha)
                continue;
            const auto s0 = static_cast<juce::int64>(from);
            const auto s1 =
                static_cast<juce::int64>(juce::jmin(end, viewStart + static_cast<double>(x + 1) * samplesPerPixel));
            const auto px = static_cast<float>(area.getX() + x);
            colouredColumn(px, px + 1.0f, s0, juce::jmax(s0 + 1, s1), peaks.summarise(s0, juce::jmax(s0 + 1, s1)),
                           alpha);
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
        if (static_cast<double>(s0) >= end)
            break;
        const auto x0 = juce::jmax(static_cast<float>(area.getX()), xForSample(static_cast<double>(s0), area));
        const auto x1 = juce::jmin(static_cast<float>(area.getRight()), xForSample(static_cast<double>(s1), area));
        if (x1 <= clipLeft || x0 >= clipRight)
            continue;
        const auto alpha = layerAlpha(layer, static_cast<double>(s0), pass);
        if (x1 > x0 && alpha >= minAlpha)
            colouredColumn(x0, x1, s0, s1, peaks.getBucket(0, i), alpha);
    }
}

void MasterWaveform::paintColumn(juce::Graphics& g, juce::Rectangle<int> area, float x0, float x1, const Bucket& b,
                                 juce::Colour peak, juce::Colour rms, Style style, float ceiling, float alpha) const
{
    const auto mode = getScaleMode();
    const auto scale = scaleAreaOf(area);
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

    // The calibrated scale: the same pixel for the same sample value, whatever the track.
    const auto top = WaveformScale::yForSample(b.max, scale, mode);
    const auto bottom = WaveformScale::yForSample(b.min, scale, mode);
    if (style == Style::ghost)
    {
        g.setColour(theme::masterWaveGhost.withMultipliedAlpha(alpha));
        fill(top, bottom);
        return;
    }

    g.setColour(peak.withMultipliedAlpha(alpha));
    fill(top, bottom);

    // The RMS body, inside the peaks.
    if (b.rms > 0.0f)
    {
        g.setColour(rms.withMultipliedAlpha(alpha));
        fill(juce::jmax(top, WaveformScale::yForSample(b.rms, scale, mode)),
             juce::jmin(bottom, WaveformScale::yForSample(-b.rms, scale, mode)));
    }

    // At or over the ceiling (0 dBFS without a limiter): red, from the ceiling out to the peak, which
    // is clipped at the edge past +1 dBFS. Over 0 dBFS: a mark at the edge too.
    const auto threshold = ceiling * overHeadroom;
    g.setColour(theme::masterWaveOver.withMultipliedAlpha(alpha));
    if (b.max >= threshold)
        fill(top, WaveformScale::yForSample(ceiling, scale, mode));
    if (b.min <= -threshold)
        fill(WaveformScale::yForSample(-ceiling, scale, mode), bottom);
    if (WaveformScale::isOver(b.max))
        g.fillRect(x0, static_cast<float>(area.getY()), width, theme::masterWaveOverMarkerPx);
    if (WaveformScale::isOver(b.min))
        g.fillRect(x0, static_cast<float>(area.getBottom()) - theme::masterWaveOverMarkerPx, width,
                   theme::masterWaveOverMarkerPx);
}

void MasterWaveform::paintReduction(juce::Graphics& g, juce::Rectangle<int> area, const Pass& pass) const
{
    // "GR" in the gap under the ruler.
    const auto label = area.withX(area.getX() - theme::masterWaveRulerWidth).withWidth(theme::masterWaveRulerWidth);
    g.setColour(theme::masterWaveRulerBed);
    g.fillRect(label);
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::loudnessLabelFontHeight));
    g.drawText("GR", label.reduced(4, 0), juce::Justification::centredLeft, false);

    g.setColour(theme::masterWaveGrBed);
    g.fillRect(area);
    if (viewLength <= 0.0 || area.getWidth() <= 0)
        return;

    const auto* live = stream.isStreaming() ? stream.getPartial().get() : nullptr;
    const auto* complete = preview != nullptr && !preview->isEmpty() ? preview.get() : nullptr;
    const auto* front = live != nullptr ? live : complete;
    const engine::MasterPreview* backdrop = live != nullptr ? complete : fadingFrom.get();

    const auto samplesPerPixel = viewLength / static_cast<double>(area.getWidth());
    const auto height = static_cast<float>(area.getHeight());
    const auto y = static_cast<float>(area.getY());
    const auto clip = g.getClipBounds();
    const auto firstX = juce::jmax(0, clip.getX() - area.getX());
    const auto lastX = juce::jmin(area.getWidth(), clip.getRight() - area.getX());

    const auto lane = [&](const engine::MasterPreview* p, Layer layer)
    {
        if (p == nullptr || p->mastered == nullptr || !p->hasChain)
            return;
        const auto& peaks = p->mastered->peaks;
        const auto length = static_cast<double>(peaks.getLengthInSamples());
        const auto end = layer == Layer::live ? juce::jmin(length, pass.edge) : length;
        for (int x = firstX; x < lastX; ++x)
        {
            const auto from = viewStart + static_cast<double>(x) * samplesPerPixel;
            if (from >= end)
                break;
            const auto alpha = layerAlpha(layer, from, pass);
            if (alpha < minAlpha)
                continue;
            const auto s0 = static_cast<juce::int64>(from);
            const auto s1 =
                static_cast<juce::int64>(juce::jmin(end, viewStart + static_cast<double>(x + 1) * samplesPerPixel));
            const auto reduction = peaks.summarise(s0, juce::jmax(s0 + 1, s1)).reductionDb;
            if (reduction <= 0.0f)
                continue;
            const auto px = static_cast<float>(area.getX() + x);
            if (reduction > theme::masterWaveHeavyGrDb)
            {
                g.setColour(theme::masterWaveGrHeavy.withMultipliedAlpha(alpha));
                g.fillRect(px, y, 1.0f, height);
            }
            g.setColour(theme::gainReduction.withMultipliedAlpha(alpha));
            g.fillRect(px, y, 1.0f, juce::jmin(1.0f, reduction / theme::masterWaveGrScaleDb) * height);
        }
    };
    if (backdrop != nullptr && !backdrop->isEmpty())
        lane(backdrop, Layer::backdrop);
    lane(front, Layer::live);

    if (live != nullptr)
    {
        const auto edgeX = xForSample(pass.edge, area);
        if (edgeX >= static_cast<float>(area.getX()) && edgeX <= static_cast<float>(area.getRight()))
            paintWriteHead(g, area, edgeX, theme::masterWaveWriteHeadGlowPx);
    }

    const auto playhead = getPlayheadSample();
    if (playhead >= viewStart && playhead <= viewStart + viewLength)
    {
        g.setColour(theme::masterWavePlayhead.withAlpha(0.6f));
        g.drawVerticalLine(juce::roundToInt(xForSample(playhead, area)), y, y + height);
    }
}

void MasterWaveform::paintOverview(juce::Graphics& g, juce::Rectangle<int> area, const Pass& pass) const
{
    g.setColour(theme::masterWaveBed);
    g.fillRect(area);
    const auto total = getTotalSamples();
    const auto* live = stream.isStreaming() ? stream.getPartial().get() : nullptr;
    const auto* complete = preview != nullptr && !preview->isEmpty() ? preview.get() : nullptr;
    const auto* front = live != nullptr ? live : complete;
    const engine::MasterPreview* backdrop = live != nullptr ? complete : fadingFrom.get();
    if (front == nullptr || total <= 0.0 || area.getWidth() <= 0)
        return;

    // Always linear, on the same calibrated scale as the waveform.
    const auto scale = scaleAreaOf(area);
    const auto samplesPerPixel = total / static_cast<double>(area.getWidth());
    const auto colour = showingOriginal() ? theme::masterWaveOriginalPeak : theme::masterWaveMasteredPeak;
    const auto clip = g.getClipBounds();
    const auto firstX = juce::jmax(0, clip.getX() - area.getX());
    const auto lastX = juce::jmin(area.getWidth(), clip.getRight() - area.getX());

    const auto strip = [&](const engine::MasterPreview* p, Layer layer)
    {
        const auto* version = versionOf(p);
        if (version == nullptr)
            return;
        const auto length = static_cast<double>(version->peaks.getLengthInSamples());
        const auto end = layer == Layer::live ? juce::jmin(length, pass.edge) : length;
        for (int x = firstX; x < lastX; ++x)
        {
            const auto from = static_cast<double>(x) * samplesPerPixel;
            if (from >= end)
                break;
            const auto alpha = layerAlpha(layer, from, pass);
            if (alpha < minAlpha)
                continue;
            const auto s0 = static_cast<juce::int64>(from);
            const auto s1 = static_cast<juce::int64>(juce::jmin(end, static_cast<double>(x + 1) * samplesPerPixel));
            const auto b = version->peaks.summarise(s0, juce::jmax(s0 + 1, s1));
            const auto top = WaveformScale::yForSample(b.max, scale, WaveformScale::Mode::linear);
            const auto bottom = WaveformScale::yForSample(b.min, scale, WaveformScale::Mode::linear);
            g.setColour(colour.withMultipliedAlpha(alpha));
            g.fillRect(static_cast<float>(area.getX() + x), top, 1.0f, juce::jmax(1.0f, bottom - top));
        }
    };

    const auto edgeX = overviewXForSample(pass.edge, area);
    if (live != nullptr && edgeX < static_cast<float>(area.getRight()))
        paintUnrendered(g, area, juce::jmax(static_cast<float>(area.getX()), edgeX));
    if (backdrop != nullptr && !backdrop->isEmpty())
        strip(backdrop, Layer::backdrop);
    strip(front, Layer::live);
    if (live != nullptr && edgeX >= static_cast<float>(area.getX()) && edgeX <= static_cast<float>(area.getRight()))
        paintWriteHead(g, area, edgeX, 0);

    // The visible range.
    const auto x0 = overviewXForSample(viewStart, area);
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
        g.drawVerticalLine(juce::roundToInt(overviewXForSample(playhead, area)), static_cast<float>(area.getY()),
                           static_cast<float>(area.getBottom()));
    }
}

} // namespace gedit::ui
