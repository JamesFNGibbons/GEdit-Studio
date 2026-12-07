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

#include "ArrangementView.h"

#include "Engine/AudioEngine.h"
#include "UI/SourceThumbnail.h"

namespace gedit::ui
{

namespace
{
constexpr int maxDropAreaHeight = 48;
constexpr double wheelScrollPixels = 300.0; // px scrolled per unit of wheel delta
constexpr double minFitBars = 8.0;          // never zoom out to less than this when fitting an empty edit
} // namespace

// =============================================================================================
class ArrangementView::TrackResizer : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit TrackResizer(ArrangementView& o) : owner(o)
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setTooltip("Drag to resize the track. Alt+scroll also resizes; double-click to fill the view.");
    }

    void paint(juce::Graphics& g) override
    {
        if (isMouseOverOrDragging())
        {
            g.setColour(theme::accent);
            g.fillRect(getLocalBounds().withSizeKeepingCentre(getWidth(), 2));
        }
    }

    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override { heightAtDragStart = owner.getTrackHeight(); }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        owner.setTrackHeight(juce::jmax(minTrackHeight, heightAtDragStart + e.getDistanceFromDragStartY()));
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { owner.setTrackHeight(0); }

private:
    ArrangementView& owner;
    int heightAtDragStart = 0;
};

// =============================================================================================
ArrangementView::ArrangementView(model::Edit& e, model::EditorState& s, engine::AudioEngine& eng,
                                 SourceThumbnail& thumb)
    : edit(e),
      editorState(s),
      engine(eng),
      thumbnail(thumb),
      barRuler(e, s, zoom, eng),
      lane(e, s, zoom, eng, thumb),
      timeRuler(e, s, zoom),
      trackHeader(e)
{
    setOpaque(true);

    addAndMakeVisible(barRuler);
    addAndMakeVisible(lane);
    addAndMakeVisible(timeRuler);
    addAndMakeVisible(trackHeader);
    addAndMakeVisible(scrollBar);

    trackResizer = std::make_unique<TrackResizer>(*this);
    addAndMakeVisible(*trackResizer); // added last so it sits above the lane and header

    scrollBar.setAutoHide(false);
    scrollBar.setColour(juce::ScrollBar::backgroundColourId, theme::panel);
    scrollBar.setColour(juce::ScrollBar::thumbColourId, theme::control);
    scrollBar.setColour(juce::ScrollBar::trackColourId, theme::panel);
    scrollBar.addListener(this);

    timeRuler.onPositionClicked = [this](double beat) { engine.setPositionBeats(beat); };
    zoom.onChange = [this] { zoomChanged(); };

    edit.addListener(this);
    editorState.addChangeListener(this);
    thumbnail.addChangeListener(this);

    lastSource = edit.getSourceFile();
    startTimerHz(60);
}

ArrangementView::~ArrangementView()
{
    stopTimer();
    zoom.onChange = nullptr;
    scrollBar.removeListener(this);
    thumbnail.removeChangeListener(this);
    editorState.removeChangeListener(this);
    edit.removeListener(this);
}

// =============================================================================================
// Layout
// =============================================================================================

void ArrangementView::paint(juce::Graphics& g)
{
    g.fillAll(theme::background);

    // Corners beside the rulers/scrollbar above and below the track header.
    const auto headerX = getWidth() - theme::trackHeaderWidth;
    g.setColour(theme::panelRaised);
    g.fillRect(headerX, 0, theme::trackHeaderWidth, theme::rulerHeight);
    g.fillRect(headerX, timeRuler.getY(), theme::trackHeaderWidth, getHeight() - timeRuler.getY());

    // Panel body under the header, level with the drop area.
    g.setColour(theme::panel);
    g.fillRect(headerX, trackHeader.getBottom(), theme::trackHeaderWidth, timeRuler.getY() - trackHeader.getBottom());

    g.setColour(theme::outline);
    g.fillRect(headerX, 0, 1, getHeight());
    g.fillRect(headerX, theme::rulerHeight - 1, theme::trackHeaderWidth, 1);
}

void ArrangementView::resized()
{
    auto r = getLocalBounds();
    const auto laneWidth = juce::jmax(1, r.getWidth() - theme::trackHeaderWidth);

    barRuler.setBounds(r.removeFromTop(theme::rulerHeight).withWidth(laneWidth));
    scrollBar.setBounds(r.removeFromBottom(scrollBarHeight).withWidth(laneWidth));
    timeRuler.setBounds(r.removeFromBottom(theme::rulerHeight).withWidth(laneWidth));

    // By default the track fills the height, leaving a short empty drop area beneath when there's
    // room. Once the user sizes it, it keeps that height (clamped to what fits).
    const auto dropArea = juce::jlimit(0, maxDropAreaHeight, r.getHeight() - minLaneHeight);
    const auto fillHeight = juce::jmax(0, r.getHeight() - dropArea);
    const auto trackHeight =
        userTrackHeight > 0 ? juce::jlimit(juce::jmin(minTrackHeight, r.getHeight()), r.getHeight(), userTrackHeight)
                            : fillHeight;

    lane.setBounds(r.withWidth(laneWidth));
    lane.setTrackHeight(trackHeight);
    trackHeader.setBounds(laneWidth, r.getY(), theme::trackHeaderWidth, trackHeight);
    trackResizer->setBounds(0, r.getY() + trackHeight - 3, getWidth(), 6);

    zoom.setViewWidth(laneWidth);
    updateZoomLimits();

    if (needsFit && getWidth() > theme::trackHeaderWidth)
    {
        needsFit = false;
        zoomToFit();
    }
    updateScrollBar();
}

// =============================================================================================
// Zoom & scroll
// =============================================================================================

void ArrangementView::updateZoomLimits()
{
    // Zoomed all the way out, the whole song (plus some room) fits in the view.
    const auto bpb = static_cast<double>(edit.getBeatGrid().getBeatsPerBar());
    const auto contentBeats = juce::jmax(edit.getLengthBeats(), minFitBars * bpb) * 1.25;
    zoom.setMinPixelsPerBeat(zoom.getViewWidth() / contentBeats);
}

void ArrangementView::updateScrollBar()
{
    const juce::ScopedValueSetter<bool> svs(updatingScrollBar, true);
    const auto bpb = static_cast<double>(edit.getBeatGrid().getBeatsPerBar());
    const auto total = juce::jmax(edit.getLengthBeats() + minFitBars * bpb, zoom.getEndBeats());
    scrollBar.setRangeLimits(0.0, total, juce::dontSendNotification);
    scrollBar.setCurrentRange(zoom.getScrollBeats(), zoom.getVisibleBeats(), juce::dontSendNotification);
    scrollBar.setSingleStepSize(bpb);
}

void ArrangementView::scrollBarMoved(juce::ScrollBar*, double newRangeStart)
{
    if (!updatingScrollBar)
        zoom.setScrollBeats(newRangeStart);
}

void ArrangementView::zoomChanged()
{
    updateScrollBar();
    repaintTimeline();
}

void ArrangementView::repaintTimeline()
{
    barRuler.repaint();
    lane.repaint();
    timeRuler.repaint();
}

double ArrangementView::zoomAnchorBeat() const
{
    if (const auto& sel = editorState.getTimeSelection())
        return (sel->start + sel->end) * 0.5;
    if (engine.isPlaying())
        return engine.getPositionBeats();
    return editorState.getInsertMarkerBeats();
}

void ArrangementView::zoomAround(double factor)
{
    auto anchorX = zoom.beatToX(zoomAnchorBeat());
    if (anchorX < 0.0 || anchorX > zoom.getViewWidth())
        anchorX = zoom.getViewWidth() * 0.5;
    zoom.setPixelsPerBeat(zoom.getPixelsPerBeat() * factor, anchorX);
}

void ArrangementView::zoomIn() { zoomAround(2.0); }
void ArrangementView::zoomOut() { zoomAround(0.5); }

void ArrangementView::zoomToFit()
{
    updateZoomLimits();
    const auto bpb = static_cast<double>(edit.getBeatGrid().getBeatsPerBar());
    const auto length = edit.hasSource() ? edit.getLengthBeats() : 0.0;
    zoom.showRange(0.0, juce::jmax(length, minFitBars * bpb) * 1.03);
}

double ArrangementView::clampScroll(double beats) const
{
    // Allow scrolling a few bars past the end of the arrangement, no further.
    const auto bpb = static_cast<double>(edit.getBeatGrid().getBeatsPerBar());
    const auto maxScroll = edit.getLengthBeats() + minFitBars * bpb - zoom.getVisibleBeats();
    return juce::jlimit(0.0, juce::jmax(0.0, maxScroll), beats);
}

void ArrangementView::scrollToBeat(double beat)
{
    zoom.setScrollBeats(clampScroll(beat - zoom.getVisibleBeats() * 0.05));
}

void ArrangementView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto x = static_cast<double>(e.getEventRelativeTo(&lane).position.x);
    const auto verticalDelta = std::abs(wheel.deltaY) >= std::abs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX;

    // Cmd+Alt+wheel: waveform vertical zoom (amplitude), like Ableton.
    if (e.mods.isCommandDown() && e.mods.isAltDown())
    {
        editorState.setWaveformZoom(editorState.getWaveformZoom() * std::pow(2.0f, verticalDelta * 2.0f));
        return;
    }

    // Alt+wheel: track height.
    if (e.mods.isAltDown())
    {
        setTrackHeight(juce::jmax(minTrackHeight, getTrackHeight() + juce::roundToInt(verticalDelta * 200.0f)));
        return;
    }

    if (e.mods.isCommandDown())
    {
        zoom.setPixelsPerBeat(zoom.getPixelsPerBeat() * std::pow(2.0, static_cast<double>(wheel.deltaY) * 2.0), x);
        return;
    }

    // One track only, so both wheel axes scroll the timeline horizontally.
    const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    const auto target =
        zoom.getScrollBeats() - static_cast<double>(delta) * wheelScrollPixels / zoom.getPixelsPerBeat();
    // Scrolling right stops a few bars past the end; scrolling left is always allowed (the view
    // may already sit past the limit after following the playhead).
    const auto current = zoom.getScrollBeats();
    zoom.setScrollBeats(target > current ? juce::jmax(current, clampScroll(target)) : target);
}

void ArrangementView::setTrackHeight(int heightOrZeroToFill)
{
    userTrackHeight = juce::jmax(0, heightOrZeroToFill);
    resized();
    repaint();
}

void ArrangementView::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    const auto x = static_cast<double>(e.getEventRelativeTo(&lane).position.x);
    zoom.setPixelsPerBeat(zoom.getPixelsPerBeat() * static_cast<double>(scaleFactor), x);
}

// =============================================================================================
// Model / transport updates
// =============================================================================================

void ArrangementView::editChanged()
{
    if (edit.getSourceFile() != lastSource)
    {
        lastSource = edit.getSourceFile();
        needsFit = true;
    }

    updateZoomLimits();
    if (needsFit && getWidth() > theme::trackHeaderWidth)
    {
        needsFit = false;
        zoomToFit();
    }

    updateScrollBar();
    repaintTimeline();
    trackHeader.repaint();
}

void ArrangementView::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &thumbnail)
        lane.repaint();
    else
        repaintTimeline(); // grid, selection, insert marker
}

void ArrangementView::timerCallback()
{
    const auto playing = engine.isPlaying();
    const auto pos = engine.getPositionBeats();

    // Follow: page the view when the playhead runs off either side.
    if (playing && editorState.isFollowEnabled())
    {
        const auto x = zoom.beatToX(pos);
        if (x < 0.0 || x > zoom.getViewWidth() - 2.0)
            zoom.setScrollBeats(pos - zoom.getVisibleBeats() * 0.02);
    }

    barRuler.setTransport(pos, playing);
    lane.setTransport(pos, playing);
    timeRuler.setTransport(pos, playing);
}

// =============================================================================================
// Drag and drop
// =============================================================================================

bool ArrangementView::isAudioFile(const juce::File& f) const
{
    auto wildcard = engine.getFormatManager().getWildcardForAllFormats();
    if (wildcard.isEmpty())
        wildcard = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a";
    return f.existsAsFile() && f.hasFileExtension(wildcard.removeCharacters("*"));
}

std::optional<juce::File> ArrangementView::fileFromDescription(const juce::var& description)
{
    if (!description.isString())
        return std::nullopt;
    const auto s = description.toString();
    if (!s.startsWith("file:"))
        return std::nullopt;
    const auto path = s.substring(5);
    if (!juce::File::isAbsolutePath(path))
        return std::nullopt;
    return juce::File(path);
}

bool ArrangementView::isInterestedInDragSource(const SourceDetails& details)
{
    const auto f = fileFromDescription(details.description);
    return f.has_value() && isAudioFile(*f);
}

void ArrangementView::itemDragEnter(const SourceDetails&) { lane.setDropHighlight(true); }
void ArrangementView::itemDragExit(const SourceDetails&) { lane.setDropHighlight(false); }

void ArrangementView::itemDropped(const SourceDetails& details)
{
    lane.setDropHighlight(false);
    if (const auto f = fileFromDescription(details.description); f && isAudioFile(*f) && onFileDropped)
        onFileDropped(*f);
}

bool ArrangementView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (isAudioFile(juce::File(path)))
            return true;
    return false;
}

void ArrangementView::fileDragEnter(const juce::StringArray&, int, int) { lane.setDropHighlight(true); }
void ArrangementView::fileDragExit(const juce::StringArray&) { lane.setDropHighlight(false); }

void ArrangementView::filesDropped(const juce::StringArray& files, int, int)
{
    lane.setDropHighlight(false);
    for (const auto& path : files)
    {
        const juce::File f(path);
        if (isAudioFile(f))
        {
            if (onFileDropped)
                onFileDropped(f);
            return; // single-source edit: first audio file wins
        }
    }
}

} // namespace gedit::ui
