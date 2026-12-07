#pragma once

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

namespace gedit
{

class AudioEngine;
class SourceThumbnail;

/** The Clip View's sample editor: the whole source waveform, zoomable and scrollable, with

    - the edit's beat grid (bars numbered along a thin ruler),
    - the focused clip's source region highlighted, with draggable start/end handles
      (snapping to the grid while quantise is on, unless Cmd is held),
    - a draggable first-downbeat marker ("1.1.1") that moves the grid,
    - the playhead, mapped into source time, while the focused clip is the one playing.

    Every drag is folded into a single undo step via Edit::beginGesture/endGesture.
    Mouse: wheel scrolls, Cmd+wheel or pinch zooms around the pointer, dragging empty space
    scrolls, double-click zooms to fit. */
class SampleEditor : public juce::Component, private juce::Timer
{
public:
    SampleEditor(Edit&, EditorState&, AudioEngine&, SourceThumbnail&);
    ~SampleEditor() override;

    /** Show this clip's region (nullopt: none). Call whenever the edit or selection changes. */
    void setClip(std::optional<juce::Uuid> clipId);
    /** Re-read the edit (source length may have changed) and repaint. */
    void refresh();

    void zoomToFit();

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;

private:
    enum class Target
    {
        none,
        clipStart,
        clipEnd,
        firstBeat,
        scroll
    };

    static constexpr int rulerHeight = 16;
    static constexpr int scrollIndicatorHeight = 3;
    static constexpr int handleHitPixels = 5;

    void timerCallback() override;

    const Clip* getClip() const;
    double getSourceLength() const { return edit.getSourceLengthSeconds(); }

    juce::Rectangle<int> getRulerArea() const { return getLocalBounds().removeFromTop(rulerHeight); }
    juce::Rectangle<int> getWaveArea() const { return getLocalBounds().withTrimmedTop(rulerHeight); }

    float secondsToX(double seconds) const;
    double xToSeconds(float x) const;
    void setViewRange(double start, double end);
    void zoomAround(double anchorSeconds, double factor);

    Target hitTestTarget(juce::Point<float>) const;
    void updateCursor(Target);

    /** Source-time position of the playhead if the focused clip is playing, else nullopt. */
    std::optional<double> computePlayheadSeconds() const;

    void paintGrid(juce::Graphics&) const;
    void paintRegion(juce::Graphics&, const Clip&) const;
    void paintFirstBeatMarker(juce::Graphics&) const;
    void paintScrollIndicator(juce::Graphics&) const;

    Edit& edit;
    EditorState& editorState;
    AudioEngine& engine;
    SourceThumbnail& thumbnail;

    std::optional<juce::Uuid> clipId;
    juce::File shownSource;
    double shownSourceLength = 0.0;

    double viewStart = 0.0, viewEnd = 1.0; // visible source range, seconds

    // Drag state.
    Target dragTarget = Target::none;
    bool inGesture = false;
    double dragStartSeconds = 0.0;   // pointer position in source time at mouse-down
    double dragStartValue = 0.0;     // the dragged value at mouse-down
    double dragOtherEdge = 0.0;      // the clip edge not being dragged
    double dragViewStart = 0.0, dragViewEnd = 0.0;

    std::optional<double> playheadSeconds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleEditor)
};

} // namespace gedit
