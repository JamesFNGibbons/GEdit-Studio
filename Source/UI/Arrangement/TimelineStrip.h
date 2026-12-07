#pragma once

#include "TimelineZoom.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Theme.h"

namespace gedit
{

/** Base for the horizontal strips of the arrangement (bar ruler, clip lane, time ruler).
    Holds the shared zoom/model references and the transport position, and repaints only
    thin strips when the playhead moves. */
class TimelineStrip : public juce::Component
{
public:
    TimelineStrip(Edit& e, EditorState& s, TimelineZoom& z) : edit(e), editorState(s), zoom(z) {}

    /** Called by the ArrangementView timer. Repaints just the old and new playhead columns. */
    void setTransport(double positionBeats, bool isPlaying)
    {
        if (isPlaying != playing)
        {
            playing = isPlaying;
            playheadBeats = positionBeats;
            repaint(); // insert marker <-> playhead swap
            return;
        }

        if (!playing)
        {
            playheadBeats = positionBeats;
            return;
        }

        const auto oldX = zoom.beatToX(playheadBeats);
        const auto newX = zoom.beatToX(positionBeats);
        if (std::abs(newX - oldX) < 0.5)
            return;

        playheadBeats = positionBeats;
        repaintColumn(oldX);
        repaintColumn(newX);
    }

    bool isPlaying() const noexcept { return playing; }
    double getPlayheadBeats() const noexcept { return playheadBeats; }

protected:
    /** Draw the playhead line (while playing) or the insert marker line (while stopped). */
    void drawPositionLine(juce::Graphics& g, float top, float bottom) const
    {
        if (playing)
        {
            const auto x = zoom.beatToXf(playheadBeats);
            g.setColour(theme::playhead);
            g.fillRect(juce::Rectangle<float>(x - 0.5f, top, 1.0f, bottom - top));
        }
        else
        {
            const auto x = zoom.beatToXf(editorState.getInsertMarkerBeats());
            g.setColour(theme::insertMarker.withAlpha(0.85f));
            g.fillRect(juce::Rectangle<float>(x - 0.5f, top, 1.0f, bottom - top));
        }
    }

    void repaintColumn(double x)
    {
        const auto xi = static_cast<int>(std::floor(x));
        repaint(xi - 6, 0, 13, getHeight());
    }

    double snapUnlessCmd(double beat, const juce::ModifierKeys& mods) const
    {
        return mods.isCommandDown() ? beat : editorState.snap(beat);
    }

    Edit& edit;
    EditorState& editorState;
    TimelineZoom& zoom;

private:
    double playheadBeats = 0.0;
    bool playing = false;
};

} // namespace gedit
