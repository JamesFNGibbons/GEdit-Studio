/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "ArrangementView.h"

#include "Engine/AudioEngine.h"
#include "UI/SourceThumbnails.h"

namespace gedit::ui
{

namespace
{
constexpr double wheelScrollPixels = 300.0; // px scrolled per unit of wheel delta
constexpr double minFitBars = 8.0;          // never zoom out to less than this when fitting an empty edit
constexpr int verticalScrollBarWidth = 8;
constexpr int resizerHeight = 6;
} // namespace

// =============================================================================================
class ArrangementView::HeaderColumn : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit HeaderColumn(ArrangementView& o) : owner(o)
    {
        setOpaque(true);
        setTooltip("Drop audio files here to add tracks. Right-click to insert an audio track.");
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::panel); // the drop area beside the lanes
        g.setColour(theme::outline);
        g.fillRect(0, 0, 1, getHeight());
    }

    // Only reached below the last header: the headers cover the rest.
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            owner.showDropAreaMenu();
    }

private:
    ArrangementView& owner;
};

// =============================================================================================
class ArrangementView::TrackResizer : public juce::Component, public juce::SettableTooltipClient
{
public:
    TrackResizer(ArrangementView& o, juce::Uuid id) : trackId(id), owner(o)
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setTooltip("Drag to resize the track. Alt+scroll also resizes; double-click to reset.");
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
    void mouseDown(const juce::MouseEvent&) override
    {
        const auto index = owner.edit.indexOfTrack(trackId);
        heightAtDragStart = index && *index < owner.layout.size() ? owner.layout.getHeight(*index) : 0;
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        owner.setTrackHeight(trackId,
                             juce::jmax(theme::minTrackHeight, heightAtDragStart + e.getDistanceFromDragStartY()));
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { owner.setTrackHeight(trackId, 0); }

    const juce::Uuid trackId;

private:
    ArrangementView& owner;
    int heightAtDragStart = 0;
};

// =============================================================================================
ArrangementView::ArrangementView(model::Edit& e, model::EditorState& s, engine::AudioEngine& eng,
                                 SourceThumbnails& thumbs)
    : edit(e),
      editorState(s),
      engine(eng),
      thumbnails(thumbs),
      barRuler(e, s, zoom, eng),
      lane(e, s, zoom, eng, thumbs),
      timeRuler(e, s, zoom)
{
    setOpaque(true);

    headerColumn = std::make_unique<HeaderColumn>(*this);
    addAndMakeVisible(barRuler);
    addAndMakeVisible(lane);
    addAndMakeVisible(timeRuler);
    addAndMakeVisible(*headerColumn);
    addAndMakeVisible(scrollBar);
    addChildComponent(verticalScrollBar);

    for (auto* bar : {&scrollBar, &verticalScrollBar})
    {
        bar->setAutoHide(false);
        bar->setColour(juce::ScrollBar::backgroundColourId, theme::panel);
        bar->setColour(juce::ScrollBar::thumbColourId, theme::control);
        bar->setColour(juce::ScrollBar::trackColourId, theme::panel);
        bar->addListener(this);
    }

    timeRuler.onPositionClicked = [this](double beat) { engine.setPositionBeats(beat); };
    zoom.onChange = [this] { zoomChanged(); };
    lane.onAutoScrollY = [this](int dy) { setScrollY(scrollY + dy); };
    lane.onDropAreaMenu = [this] { showDropAreaMenu(); };
    lane.onRenameTrack = [this](const juce::Uuid& id)
    {
        for (auto& h : headers)
            if (h->getTrackId() == id)
                h->startRename();
    };

    edit.addListener(this);
    editorState.addChangeListener(this);
    thumbnails.addChangeListener(this);

    if (const auto* primary = edit.getPrimarySource())
        lastPrimarySource = primary->id;
    updateTracks();
    startTimerHz(60);
}

ArrangementView::~ArrangementView()
{
    stopTimer();
    zoom.onChange = nullptr;
    scrollBar.removeListener(this);
    verticalScrollBar.removeListener(this);
    thumbnails.removeChangeListener(this);
    editorState.removeChangeListener(this);
    edit.removeListener(this);
}

// =============================================================================================
// Layout
// =============================================================================================

void ArrangementView::paint(juce::Graphics& g)
{
    g.fillAll(theme::background);

    // Corners beside the rulers/scrollbar above and below the track headers.
    const auto headerX = getWidth() - theme::trackHeaderWidth;
    g.setColour(theme::panelRaised);
    g.fillRect(headerX, 0, theme::trackHeaderWidth, theme::rulerHeight);
    g.fillRect(headerX, timeRuler.getY(), theme::trackHeaderWidth, getHeight() - timeRuler.getY());

    g.setColour(theme::outline);
    g.fillRect(headerX, 0, 1, getHeight());
    g.fillRect(headerX, theme::rulerHeight - 1, theme::trackHeaderWidth, 1);
}

juce::Rectangle<int> ArrangementView::getTracksArea() const
{
    return getLocalBounds().withTrimmedTop(theme::rulerHeight).withTrimmedBottom(theme::rulerHeight + scrollBarHeight);
}

void ArrangementView::resized()
{
    auto r = getLocalBounds();
    const auto laneWidth = getLaneWidth();

    barRuler.setBounds(r.removeFromTop(theme::rulerHeight).withWidth(laneWidth));
    scrollBar.setBounds(r.removeFromBottom(scrollBarHeight).withWidth(laneWidth));
    timeRuler.setBounds(r.removeFromBottom(theme::rulerHeight).withWidth(laneWidth));
    lane.setBounds(r.withWidth(laneWidth));

    layoutTracks();

    zoom.setViewWidth(laneWidth);
    updateZoomLimits();

    if (needsFit && getWidth() > theme::trackHeaderWidth)
    {
        needsFit = false;
        zoomToFit();
    }
    updateScrollBar();
}

void ArrangementView::layoutTracks()
{
    const auto area = getTracksArea();
    const auto laneWidth = lane.getWidth();
    const auto& tracks = edit.getTracks();

    std::vector<int> heights;
    for (const auto& t : tracks)
    {
        const auto it = userHeights.find(t.id);
        heights.push_back(it != userHeights.end() ? it->second : 0);
    }

    TrackLayout::Params params;
    params.availableHeight = area.getHeight();
    params.defaultHeight = theme::defaultTrackHeight;
    params.minHeight = theme::minTrackHeight;
    params.minFillHeight = minLaneHeight;
    layout = TrackLayout::compute(heights, params);
    scrollY = juce::jlimit(0, layout.maxScroll(area.getHeight()), scrollY);

    // Vertical scrollbar at the far right while the tracks don't fit.
    const bool overflow = layout.maxScroll(area.getHeight()) > 0;
    verticalScrollBar.setVisible(overflow);
    auto headerArea = area.withLeft(laneWidth);
    if (overflow)
    {
        verticalScrollBar.setBounds(headerArea.removeFromRight(verticalScrollBarWidth));
        verticalScrollBar.setRangeLimits(0.0, static_cast<double>(layout.contentHeight), juce::dontSendNotification);
        verticalScrollBar.setCurrentRange(static_cast<double>(scrollY), static_cast<double>(area.getHeight()),
                                          juce::dontSendNotification);
        verticalScrollBar.setSingleStepSize(static_cast<double>(theme::defaultTrackHeight) / 4.0);
    }
    headerColumn->setBounds(headerArea);

    for (size_t i = 0; i < headers.size() && static_cast<int>(i) < layout.size(); ++i)
    {
        const auto index = static_cast<int>(i);
        headers[i]->setBounds(0, layout.getTop(index) - scrollY, headerArea.getWidth(), layout.getHeight(index));
    }

    for (size_t i = 0; i < resizers.size() && static_cast<int>(i) < layout.size(); ++i)
    {
        const auto y = area.getY() + layout.getBottom(static_cast<int>(i)) - scrollY - resizerHeight / 2;
        auto& resizer = *resizers[i];
        resizer.setBounds(0, y, laneWidth + headerArea.getWidth(), resizerHeight);
        resizer.setVisible(y >= area.getY() && y + resizerHeight <= area.getBottom());
    }

    lane.setLayout(layout, scrollY);
}

void ArrangementView::setScrollY(int y)
{
    const auto clamped = juce::jlimit(0, layout.maxScroll(getTracksArea().getHeight()), y);
    if (clamped != scrollY)
    {
        scrollY = clamped;
        layoutTracks();
    }
}

void ArrangementView::updateTracks()
{
    const auto& tracks = edit.getTracks();

    // Reuse headers by track id, so a reorder or rename keeps them (and any edit in progress).
    bool sameTracks = headers.size() == tracks.size();
    for (size_t i = 0; sameTracks && i < tracks.size(); ++i)
        sameTracks = headers[i]->getTrackId() == tracks[i].id;

    if (!sameTracks)
    {
        std::vector<std::unique_ptr<TrackHeader>> old;
        std::swap(old, headers);
        for (const auto& t : tracks)
        {
            auto it = std::find_if(old.begin(), old.end(),
                                   [&](const auto& h) { return h != nullptr && h->getTrackId() == t.id; });
            if (it != old.end())
            {
                headers.push_back(std::move(*it));
                continue;
            }

            auto header = std::make_unique<TrackHeader>(edit, editorState);
            header->setStemMenuActions(stemActions);
            const auto id = t.id;
            header->onReorderDrag = [this, id](int y) { reorderDrag(id, y); };
            header->onReorderEnd = [this, id](bool commit) { reorderEnd(id, commit); };
            header->onShowDevices = [this]
            {
                if (onShowDevices)
                    onShowDevices();
            };
            headerColumn->addAndMakeVisible(*header);
            headers.push_back(std::move(header));
        }

        resizers.clear();
        for (const auto& t : tracks)
        {
            resizers.push_back(std::make_unique<TrackResizer>(*this, t.id));
            addAndMakeVisible(*resizers.back()); // above the lanes and headers
        }

        // Forget heights of tracks that are gone.
        for (auto it = userHeights.begin(); it != userHeights.end();)
            it = edit.findTrack(it->first) == nullptr ? userHeights.erase(it) : std::next(it);
    }

    for (size_t i = 0; i < tracks.size(); ++i)
        headers[i]->setTrack(tracks[i], static_cast<int>(i));

    layoutTracks();
}

void ArrangementView::setTrackHeight(const juce::Uuid& trackId, int heightOrZeroForDefault)
{
    if (heightOrZeroForDefault > 0)
        userHeights[trackId] = juce::jmax(theme::minTrackHeight, heightOrZeroForDefault);
    else
        userHeights.erase(trackId);
    layoutTracks();
}

void ArrangementView::fitTrackHeights()
{
    userHeights.clear();
    const auto& tracks = edit.getTracks();
    if (tracks.size() > 1)
    {
        const TrackLayout::Params params;
        const auto each = juce::jmax(theme::minTrackHeight, (getTracksArea().getHeight() - params.minDropArea) /
                                                                static_cast<int>(tracks.size()));
        for (const auto& t : tracks)
            userHeights[t.id] = each;
    }
    scrollY = 0;
    layoutTracks();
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

void ArrangementView::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &verticalScrollBar)
        setScrollY(juce::roundToInt(newRangeStart));
    else if (!updatingScrollBar)
        zoom.setScrollBeats(newRangeStart);
}

void ArrangementView::zoomChanged()
{
    updateScrollBar();
    repaintTimeline();
    if (onViewChanged)
        onViewChanged();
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
    const auto local = e.getEventRelativeTo(&lane).position;
    const auto x = static_cast<double>(local.x);
    const auto verticalDelta = std::abs(wheel.deltaY) >= std::abs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX;

    // Cmd+Alt+wheel: waveform vertical zoom (amplitude), like Ableton.
    if (e.mods.isCommandDown() && e.mods.isAltDown())
    {
        editorState.setWaveformZoom(editorState.getWaveformZoom() * std::pow(2.0f, verticalDelta * 2.0f));
        return;
    }

    // Alt+wheel: height of the track under the pointer (or the selected / only track).
    if (e.mods.isAltDown())
    {
        auto index = layout.trackAt(lane.toContentY(local.y));
        if (!index)
            if (const auto selected = editorState.getSelectedTrack())
                index = edit.indexOfTrack(*selected);
        if (!index && layout.size() == 1)
            index = 0;
        if (index && *index < layout.size())
        {
            const auto& id = edit.getTracks()[static_cast<size_t>(*index)].id;
            setTrackHeight(id, juce::jmax(theme::minTrackHeight,
                                          layout.getHeight(*index) + juce::roundToInt(verticalDelta * 200.0f)));
        }
        return;
    }

    if (e.mods.isCommandDown())
    {
        zoom.setPixelsPerBeat(zoom.getPixelsPerBeat() * std::pow(2.0, static_cast<double>(wheel.deltaY) * 2.0), x);
        return;
    }

    // With more tracks than fit, an upright wheel scrolls through them; sideways swipes and Shift
    // scroll the timeline. Otherwise both axes scroll the timeline.
    const bool canScrollVertically = layout.maxScroll(getTracksArea().getHeight()) > 0;
    if (canScrollVertically && !e.mods.isShiftDown() && std::abs(wheel.deltaY) >= std::abs(wheel.deltaX))
    {
        setScrollY(scrollY - juce::roundToInt(wheel.deltaY * static_cast<float>(wheelScrollPixels)));
        return;
    }

    const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    const auto target =
        zoom.getScrollBeats() - static_cast<double>(delta) * wheelScrollPixels / zoom.getPixelsPerBeat();
    // Scrolling right stops a few bars past the end; scrolling left is always allowed (the view
    // may already sit past the limit after following the playhead).
    const auto current = zoom.getScrollBeats();
    zoom.setScrollBeats(target > current ? juce::jmax(current, clampScroll(target)) : target);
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
    const auto* primary = edit.getPrimarySource();
    const auto primaryId = primary != nullptr ? primary->id : juce::Uuid::null();
    if (primaryId != lastPrimarySource)
    {
        lastPrimarySource = primaryId;
        needsFit = true;
    }

    updateTracks();
    updateZoomLimits();
    if (needsFit && getWidth() > theme::trackHeaderWidth)
    {
        needsFit = false;
        zoomToFit();
    }

    updateScrollBar();
    repaintTimeline();
}

void ArrangementView::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &thumbnails)
    {
        lane.repaint();
        return;
    }

    // Grid, selection, insert marker; headers show the track selection.
    const auto& tracks = edit.getTracks();
    for (size_t i = 0; i < tracks.size() && i < headers.size(); ++i)
        headers[i]->setTrack(tracks[i], static_cast<int>(i));
    repaintTimeline();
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

    // Meters at half the rate (~30 Hz).
    if ((++meterTick & 1) == 0)
        for (auto& h : headers)
            if (h->isShowing())
                h->updateMeter(engine);
}

// =============================================================================================
// Track reordering (drag a header)
// =============================================================================================

void ArrangementView::reorderDrag(const juce::Uuid& trackId, int headerColumnY)
{
    const auto from = edit.indexOfTrack(trackId);
    if (!from)
        return;

    const auto contentY = headerColumnY + scrollY;
    const auto to = layout.reorderIndex(*from, contentY);
    reorderIndex = to;

    // The line sits between the tracks it would land between.
    lane.setDropIndicator(layout.insertLineY(to <= *from ? to : to + 1));

    const auto area = getTracksArea();
    const auto viewY = headerColumnY;
    if (viewY < 0)
        setScrollY(scrollY + juce::jmax(-30, viewY));
    else if (viewY > area.getHeight())
        setScrollY(scrollY + juce::jmin(30, viewY - area.getHeight()));
}

void ArrangementView::reorderEnd(const juce::Uuid& trackId, bool commit)
{
    lane.setDropIndicator(std::nullopt);
    const auto target = reorderIndex;
    reorderIndex.reset();
    if (commit && target && edit.indexOfTrack(trackId) != target)
        edit.moveTrack(trackId, *target);
}

void ArrangementView::setStemMenuActions(const StemMenuActions* actions)
{
    stemActions = actions;
    lane.setStemMenuActions(actions);
    for (auto& header : headers)
        header->setStemMenuActions(actions);
}

void ArrangementView::showDropAreaMenu()
{
    enum
    {
        menuInsertTrack = 1
    };
    juce::PopupMenu m;
    m.addItem(menuInsertTrack, "Insert Audio Track");

    juce::Component::SafePointer<ArrangementView> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(),
                    [safe](int result)
                    {
                        if (safe == nullptr || result != menuInsertTrack)
                            return;
                        // Below the last track, so it goes at the end (Cmd+T puts it below the selection).
                        const auto id = safe->edit.addTrack();
                        safe->editorState.clearClipSelection();
                        safe->editorState.setTimeSelection(std::nullopt);
                        safe->editorState.selectTrack(id);
                    });
}

// =============================================================================================
// Drag and drop
// =============================================================================================

bool ArrangementView::isAudioFile(const juce::File& f) const
{
    auto wildcard = engine.getAudioFormats().getReadWildcard();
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

ArrangementView::DropTarget ArrangementView::getDropTarget(juce::Point<int> p) const
{
    const auto lanePoint = p - lane.getPosition();
    DropTarget target;
    const auto contentY = lane.toContentY(static_cast<float>(lanePoint.y));
    target.insertIndex = layout.dropInsertIndex(contentY);
    if (const auto t = layout.trackAt(contentY);
        t && *t < static_cast<int>(edit.getTracks().size()) && edit.getTracks()[static_cast<size_t>(*t)].clips.empty())
        target.intoTrack = *t;

    // Bar 1 of the file lands on a bar while quantise is on.
    auto beat = juce::jmax(0.0, zoom.xToBeat(juce::jlimit(0, lane.getWidth(), lanePoint.x)));
    if (editorState.isQuantiseEnabled())
    {
        const auto bpb = static_cast<double>(edit.getBeatGrid().getBeatsPerBar());
        beat = std::round(beat / bpb) * bpb;
    }
    target.beat = beat;
    return target;
}

void ArrangementView::showDropIndicator(juce::Point<int> p)
{
    const auto target = getDropTarget(p);
    lane.setDropIndicator(layout.insertLineY(target.insertIndex),
                          edit.hasSource() ? std::optional<double>(target.beat) : std::nullopt, target.intoTrack);
}

void ArrangementView::hideDropIndicator() { lane.setDropIndicator(std::nullopt); }

void ArrangementView::dropFiles(const juce::Array<juce::File>& files, juce::Point<int> p)
{
    hideDropIndicator();
    if (files.isEmpty() || !onFilesDropped)
        return;
    const auto target = getDropTarget(p);
    std::optional<juce::Uuid> intoTrack;
    if (target.intoTrack)
        intoTrack = edit.getTracks()[static_cast<size_t>(*target.intoTrack)].id;
    onFilesDropped(files, target.insertIndex, intoTrack, target.beat);
}

bool ArrangementView::isInterestedInDragSource(const SourceDetails& details)
{
    const auto f = fileFromDescription(details.description);
    return f.has_value() && isAudioFile(*f);
}

void ArrangementView::itemDragEnter(const SourceDetails& d) { showDropIndicator(d.localPosition); }
void ArrangementView::itemDragMove(const SourceDetails& d) { showDropIndicator(d.localPosition); }
void ArrangementView::itemDragExit(const SourceDetails&) { hideDropIndicator(); }

void ArrangementView::itemDropped(const SourceDetails& details)
{
    juce::Array<juce::File> files;
    if (const auto f = fileFromDescription(details.description); f && isAudioFile(*f))
        files.add(*f);
    dropFiles(files, details.localPosition);
}

bool ArrangementView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (isAudioFile(juce::File(path)))
            return true;
    return false;
}

void ArrangementView::fileDragEnter(const juce::StringArray&, int x, int y) { showDropIndicator({x, y}); }
void ArrangementView::fileDragMove(const juce::StringArray&, int x, int y) { showDropIndicator({x, y}); }
void ArrangementView::fileDragExit(const juce::StringArray&) { hideDropIndicator(); }

void ArrangementView::filesDropped(const juce::StringArray& paths, int x, int y)
{
    juce::Array<juce::File> files;
    for (const auto& path : paths)
        if (const juce::File f(path); isAudioFile(f))
            files.add(f);
    dropFiles(files, {x, y});
}

} // namespace gedit::ui
