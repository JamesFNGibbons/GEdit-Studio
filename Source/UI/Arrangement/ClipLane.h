#pragma once

#include "TimelineStrip.h"

namespace gedit
{

class AudioEngine;
class SourceThumbnail;

/** The audio track lane: grid, clips (painted directly, no child components), time selection,
    insert marker / playhead, and the empty drop area underneath.

    Mouse (snapped to the EditorState grid; hold Cmd to bypass the grid):
      - title strip: click selects (Shift/Cmd toggles in the selection), drag moves the
        selected clips;
      - within ~5 px of a clip edge (body): trim that edge;
      - body / empty lane: click sets the insert marker (and the playhead when stopped), drag makes
        a time selection, Shift-click extends it. Clicking a clip body focuses that clip;
        clicking empty lane clears the clip selection;
      - double-click a clip: select it;
      - right-click a clip: Split / Delete / Rename / Colour / Reset Gain menu.

    Moves and trims are previewed while dragging and committed on mouse-up as one undo step,
    because Edit overwrites whatever a clip lands on: committing every mouse move would chew
    through the neighbours the clip passes over. */
class ClipLane : public TimelineStrip
{
public:
    ClipLane(Edit&, EditorState&, TimelineZoom&, AudioEngine&, SourceThumbnail&);
    ~ClipLane() override;

    /** Height of the track itself; anything below it is the empty drop area. */
    void setTrackHeight(int h);
    int getTrackHeight() const noexcept { return trackHeight; }

    /** Highlight the lane while a file is dragged over it. */
    void setDropHighlight(bool shouldHighlight);

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    enum class Zone { empty, title, body, trimStart, trimEnd };
    struct Hit
    {
        Zone zone = Zone::empty;
        const Clip* clip = nullptr;
    };
    enum class Drag { none, move, trimStart, trimEnd, timeSelect };

    Hit hitTestClips(juce::Point<float>) const;
    void paintGrid(juce::Graphics&, juce::Rectangle<int> area) const;
    void paintClip(juce::Graphics&, const Clip&, double displayStartBeats, bool selected) const;
    void paintGhost(juce::Graphics&, const Clip&) const;

    void showClipMenu(const Clip&, double beat);
    void showRenameDialog(const juce::Uuid& id);
    void autoScroll(const juce::MouseEvent&);
    void setPositionFromClick(double beat);

    AudioEngine& engine;
    SourceThumbnail& thumbnail;

    int trackHeight = 120;
    bool dropHighlight = false;

    // --- drag state -------------------------------------------------------------------------------
    Drag drag = Drag::none;
    bool dragStarted = false;           ///< past the small threshold that separates click from drag
    double beatAtDown = 0.0;
    juce::Uuid dragClipId;              ///< clip grabbed for move/trim
    double dragClipStartAtDown = 0.0;
    juce::Array<juce::Uuid> movingIds;  ///< clips being moved
    double moveDelta = 0.0;             ///< previewed move offset, beats
    Clip trimPreview;                   ///< previewed trimmed clip
    double selectionAnchor = 0.0;       ///< fixed end of the time selection being dragged

    std::unique_ptr<juce::AlertWindow> renameWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipLane)
};

} // namespace gedit
