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

#pragma once

#include "BeatGrid.h"
#include "Clip.h"

#include <juce_data_structures/juce_data_structures.h>

#include <functional>
#include <optional>
#include <vector>

namespace gedit::model
{

/** A half-open range on the timeline, in beats. */
struct BeatRange
{
    double start = 0.0;
    double end = 0.0;

    double length() const noexcept { return end - start; }
    bool isEmpty() const noexcept { return end <= start; }
    bool contains(double beat) const noexcept { return beat >= start && beat < end; }
    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const BeatRange&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

/** Copied arrangement material: clips positioned relative to the start of what was copied. */
struct ClipboardContent
{
    std::vector<Clip> clips; ///< timelineStartBeats relative to 0
    double lengthBeats = 0.0;

    bool isEmpty() const noexcept { return clips.empty() || lengthBeats <= 0.0; }
};

struct LoopRegion
{
    BeatRange range{0.0, 16.0};
    bool enabled = false;
    bool operator==(const LoopRegion&) const = default;
};

/** A DJ edit: one source track, its beat grid, the clips arranged on the timeline and the loop.

    Everything that changes the edit goes through this class, is undoable, and notifies listeners
    synchronously on the message thread. Clips are kept sorted by timeline start and never overlap:
    operations that would overlap overwrite the clips underneath, as in Ableton's arrangement view.

    By default each operation is its own undo step. Wrap a mouse drag in beginGesture()/endGesture()
    to fold every change made during it into one undo step. */
class Edit
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void editChanged() = 0;
    };

    /** Everything a project file stores: the source, grid, arrangement and loop.
        Compare two of these to tell whether the edit has changed since it was saved. */
    struct ProjectState
    {
        juce::File sourceFile;
        double sourceLengthSeconds = 0.0;
        BeatGrid grid;
        std::vector<Clip> clips;
        LoopRegion loop;

        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
        bool operator==(const ProjectState&) const = default;
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
    };

    Edit() = default;

    void addListener(Listener* l) { listeners.add(l); }
    void removeListener(Listener* l) { listeners.remove(l); }

    // --- source -------------------------------------------------------------------------------
    /** Set a new source, clear undo history and lay one clip over the whole file,
        positioned so the grid's first downbeat lands on a bar line of the timeline. */
    void setSource(const juce::File& file, double lengthSeconds);
    const juce::File& getSourceFile() const noexcept { return sourceFile; }
    double getSourceLengthSeconds() const noexcept { return sourceLengthSeconds; }
    bool hasSource() const noexcept { return sourceLengthSeconds > 0.0; }

    // --- project ------------------------------------------------------------------------------
    /** The current state, for saving. Message thread. */
    ProjectState getProjectState() const;

    /** Replace everything with a loaded project: clears undo history and notifies listeners.
        Clips are sorted; the caller is responsible for the source audio. Message thread. */
    void loadProjectState(const ProjectState& project);

    // --- grid ---------------------------------------------------------------------------------
    const BeatGrid& getBeatGrid() const noexcept { return state.grid; }
    void setBeatGrid(const BeatGrid& grid);
    void setBpm(double bpm);
    void setFirstBeatSeconds(double seconds);
    double secondsPerBeat() const noexcept { return state.grid.secondsPerBeat(); }

    // --- clips --------------------------------------------------------------------------------
    const std::vector<Clip>& getClips() const noexcept { return state.clips; }
    const Clip* findClip(const juce::Uuid& id) const;
    std::optional<size_t> indexOf(const juce::Uuid& id) const;
    /** The clip covering a timeline position, if any. */
    const Clip* clipAt(double beat) const;

    double getClipLengthBeats(const Clip& c) const noexcept { return c.getSourceLengthSeconds() / secondsPerBeat(); }
    double getClipEndBeats(const Clip& c) const noexcept { return c.timelineStartBeats + getClipLengthBeats(c); }
    BeatRange getClipRange(const Clip& c) const noexcept { return {c.timelineStartBeats, getClipEndBeats(c)}; }
    /** End of the last clip, in beats. */
    double getLengthBeats() const noexcept;

    /** Replace the arrangement with one clip spanning the whole source (see setSource). */
    void resetToSingleClip();

    /** Split whichever clip covers `beat`. Returns the id of the new right-hand clip. */
    std::optional<juce::Uuid> splitAt(double beat);
    /** Split every clip that crosses either edge of the range (Ableton Cmd+E with a selection). */
    void splitRange(BeatRange range);

    void deleteClips(const juce::Array<juce::Uuid>& ids);
    /** Clear audio inside the range, leaving a gap. */
    void clearRange(BeatRange range);
    /** Remove the range and pull everything after it left (Ableton "Delete Time"). */
    void deleteTime(BeatRange range);
    /** Insert a copy of the range straight after it, pushing later material right
        (Ableton "Duplicate Time"). */
    void duplicateTime(BeatRange range);
    /** Insert silence at `range.start`, pushing later material right (Ableton "Insert Silence"). */
    void insertSilence(BeatRange range);

    /** Move a clip; it overwrites whatever it lands on. */
    void moveClip(const juce::Uuid& id, double newStartBeats);
    /** Move several clips by the same offset, keeping their spacing. */
    void moveClips(const juce::Array<juce::Uuid>& ids, double deltaBeats);
    // --- clipboard ----------------------------------------------------------------------------
    /** The material inside `range` (clips are cut at its edges). Empty gaps keep their length. */
    ClipboardContent copyTime(BeatRange range) const;
    /** Whole clips, positioned relative to the earliest one. */
    ClipboardContent copySelectedClips(const juce::Array<juce::Uuid>& ids) const;
    /** Paste at `atBeats`, overwriting whatever is under the pasted span. Returns the new clips' ids. */
    juce::Array<juce::Uuid> paste(const ClipboardContent& content, double atBeats);

    /** Copy several clips by the same offset (Alt-drag). Copies get new ids and overwrite what they
        land on; the originals stay put unless a copy lands on them. Returns the copies' ids. */
    juce::Array<juce::Uuid> copyClips(const juce::Array<juce::Uuid>& ids, double deltaBeats);
    /** Trim the left edge to a new timeline position (the audio under it stays put). */
    void trimClipStart(const juce::Uuid& id, double newStartBeats);
    /** Trim the right edge to a new timeline position. */
    void trimClipEnd(const juce::Uuid& id, double newEndBeats);
    /** Set which part of the source a clip plays, keeping its timeline start. */
    void setClipSourceRange(const juce::Uuid& id, double sourceStartSeconds, double sourceEndSeconds);

    void setClipGain(const juce::Uuid& id, float gainDb);
    void setClipName(const juce::Uuid& id, const juce::String& name);
    void setClipColour(const juce::Uuid& id, juce::Colour colour);

    // --- loop ---------------------------------------------------------------------------------
    const LoopRegion& getLoop() const noexcept { return state.loop; }
    void setLoop(const LoopRegion& loop);
    void setLoopEnabled(bool enabled);

    // --- undo ---------------------------------------------------------------------------------
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    bool undo() { return undoManager.undo(); }
    bool redo() { return undoManager.redo(); }

    void beginGesture(const juce::String& name);
    void endGesture();

    static constexpr double epsilon = 1.0e-9;

private:
    struct State
    {
        BeatGrid grid;
        std::vector<Clip> clips;
        LoopRegion loop;
    };

    class SnapshotAction;

    /** Apply a change to a copy of the state and record it as an undoable step. */
    void modify(const juce::String& actionName, const std::function<void(State&)>& change);
    void restore(const State& s);
    void notify();

    // Pure helpers operating on a clip list.
    static void sortClips(std::vector<Clip>&);
    static std::optional<size_t> splitClipsAt(std::vector<Clip>&, double beat, double spb);
    static void removeRange(std::vector<Clip>&, BeatRange, double spb);
    static void shiftFrom(std::vector<Clip>&, double fromBeat, double delta);
    static juce::Array<juce::Uuid> placeClips(State& s, const juce::Array<juce::Uuid>& ids, double deltaBeats,
                                              bool keepOriginals);
    static std::vector<Clip> copyRange(const std::vector<Clip>&, BeatRange, double spb);

    juce::File sourceFile;
    double sourceLengthSeconds = 0.0;
    State state;

    juce::UndoManager undoManager{0, 100};
    int gestureDepth = 0;
    juce::ListenerList<Listener> listeners;
};

/** Colours given to new clips, in order. */
juce::Colour clipColourForIndex(int index);

} // namespace gedit::model
