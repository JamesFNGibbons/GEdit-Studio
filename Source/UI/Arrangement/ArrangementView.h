#pragma once

#include "BarRuler.h"
#include "ClipLane.h"
#include "TimeRuler.h"
#include "TimelineZoom.h"
#include "TrackHeader.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

class AudioEngine;
class SourceThumbnail;

/** Ableton-style arrangement: bar ruler + loop brace on top, the audio track lane with its
    header on the right, a min:sec ruler and a horizontal scrollbar at the bottom.

    Accepts browser drags (description "file:<absolute path>") and OS file drops of audio files
    and reports them through onFileDropped. Wheel / trackpad scrolls horizontally; Cmd+wheel or
    pinch zooms around the mouse. Keyboard shortcuts are left to the main window. */
class ArrangementView : public juce::Component,
                        public juce::DragAndDropTarget,
                        public juce::FileDragAndDropTarget,
                        private Edit::Listener,
                        private juce::ChangeListener,
                        private juce::ScrollBar::Listener,
                        private juce::Timer
{
public:
    ArrangementView(Edit&, EditorState&, AudioEngine&, SourceThumbnail&);
    ~ArrangementView() override;

    /** Zoom by a factor of two around the time selection, the playhead (while playing) or the
        insert marker, whichever applies; falls back to the view centre if that is off-screen. */
    void zoomIn();
    void zoomOut();
    /** Fit the whole arrangement (or a few bars if empty) into view. */
    void zoomToFit();
    /** Scroll so `beat` sits near the left edge of the view (zoom unchanged). */
    void scrollToBeat(double beat);

    /** Track height in px; 0 = fill the available height (the default). Clamped to what fits. */
    void setTrackHeight(int heightOrZeroToFill);
    int getTrackHeight() const noexcept { return lane.getTrackHeight(); }

    /** External file drop or browser drag of an audio file. */
    std::function<void(const juce::File&)> onFileDropped;

    // juce::Component
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;

    // juce::DragAndDropTarget (browser)
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    // juce::FileDragAndDropTarget (OS)
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    static constexpr int minLaneHeight = 120;
    static constexpr int minTrackHeight = 40;
    static constexpr int scrollBarHeight = 10;
    /** Smallest size the view lays out sensibly at. */
    static constexpr int minimumHeight = 2 * theme::rulerHeight + minLaneHeight + scrollBarHeight;

private:
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void scrollBarMoved(juce::ScrollBar*, double newRangeStart) override;
    void timerCallback() override;

    void zoomChanged();
    void updateZoomLimits();
    void updateScrollBar();
    void zoomAround(double factor);
    double clampScroll(double beats) const;
    double zoomAnchorBeat() const;
    void repaintTimeline();

    bool isAudioFile(const juce::File&) const;
    static std::optional<juce::File> fileFromDescription(const juce::var& description);

    Edit& edit;
    EditorState& editorState;
    AudioEngine& engine;
    SourceThumbnail& thumbnail;

    TimelineZoom zoom;
    BarRuler barRuler;
    ClipLane lane;
    TimeRuler timeRuler;
    TrackHeader trackHeader;
    juce::ScrollBar scrollBar{false};

    /** Drag handle on the track's bottom edge (Ableton: drag to resize, double-click to reset). */
    class TrackResizer;
    std::unique_ptr<TrackResizer> trackResizer;
    int userTrackHeight = 0; ///< 0 = fill

    juce::File lastSource;
    bool needsFit = true;     ///< zoom to fit once the view has a size / a new source arrives
    bool updatingScrollBar = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArrangementView)
};

} // namespace gedit
