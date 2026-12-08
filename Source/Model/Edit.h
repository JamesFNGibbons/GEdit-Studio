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

#pragma once

#include "BeatGrid.h"
#include "Clip.h"
#include "ClipTiming.h"
#include "Source.h"
#include "Track.h"
#include "WarpMarkers.h"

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

/** A copied clip and the track it came from, relative to the first copied track. */
struct ClipboardClip
{
    int trackOffset = 0;
    Clip clip; ///< timelineStartBeats relative to the start of what was copied
};

/** Copied arrangement material, possibly spanning several tracks. */
struct ClipboardContent
{
    std::vector<ClipboardClip> clips;
    double lengthBeats = 0.0;
    int firstTrackIndex = 0; ///< the track it was copied from (where paste puts it by default)
    int trackSpan = 1;       ///< how many tracks it covers; paste clears the span on each of them

    bool isEmpty() const noexcept { return clips.empty() || lengthBeats <= 0.0; }
};

/** One separated stem to put on a track of its own (see Edit::addTracksMirroring). */
struct StemFile
{
    juce::String name;          ///< the new track's name, e.g. "Vocals"
    juce::File file;            ///< the stem's audio: the original's rate and length, sample-aligned
    double lengthSeconds = 0.0; ///< the stem file's decoded length
};

/** What a moved, copied or dropped clip does to the clips it lands on. */
enum class PlaceMode
{
    /** Ableton's default: whatever is under the clip is removed. */
    overwrite,
    /** As overwrite, but where the clip lands over the end of a clip (or the start of one), the
        overlapped stretch becomes a crossfade: the clip's own fade-in (or fade-out) is set to the
        overlap, and the clip underneath keeps playing from its source under it. */
    crossfade
};

struct LoopRegion
{
    BeatRange range{0.0, 16.0};
    bool enabled = false;
    bool operator==(const LoopRegion&) const = default;
};

/** A DJ edit: the project tempo, the audio files used, the tracks of clips arranged on the timeline,
    and the loop.

    Everything that changes the edit goes through this class, is undoable, and notifies listeners
    synchronously on the message thread. On each track, clips are kept sorted by timeline start and
    never overlap: operations that would overlap overwrite the clips underneath, as in Ableton's
    arrangement view (or, with PlaceMode::crossfade, crossfade into them). Clip fades follow
    their edges: a split leaves the left part no fade-out and the right part no fade-in, and every
    change clamps fades to their clip (Clip::clampFades). Time operations (split at a position,
    delete/duplicate/insert time, clear a range) apply to every track so they stay in sync; clip
    operations apply to the clips given. Split can also be limited to some tracks, and duplicateRange
    overwrites rather than inserts, so it can be too.

    The project grid (getBeatGrid) is the tempo of the timeline. It is stored apart from the sources:
    each Source keeps only its own detected or set tempo and bar 1 (see getSourceGrid). A first file's
    tempo becomes the project's in explicit steps (adding the first file with a known grid, or setting
    the grid of a first file the project still follows), never by sharing storage. Timeline positions
    are in beats; how a clip's audio maps onto them is ClipTiming's job (an unwarped clip plays at its
    source's own speed, a warped one is time-stretched to the project tempo; every clip keeps its
    source's tempo in Clip::sourceBpm, copied on every change).

    By default each operation is its own undo step. Wrap a mouse drag in beginGesture()/endGesture()
    to fold every change made during it into one undo step. Message thread only. */
class Edit
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void editChanged() = 0;
    };

    /** Everything a project file stores. Compare two to tell whether the edit has changed. */
    struct ProjectState
    {
        BeatGrid grid;
        std::vector<Source> sources;
        std::vector<Track> tracks;
        LoopRegion loop;
        MasterMix master;

        bool operator==(const ProjectState&) const = default;
    };

    Edit() = default;

    void addListener(Listener* l) { listeners.add(l); }
    void removeListener(Listener* l) { listeners.remove(l); }

    // --- project ------------------------------------------------------------------------------
    /** Start a new edit from one file: one track with one clip over the whole file, positioned so the
        grid's first downbeat lands on a bar line. `soundStartSeconds` is where the file's sound starts
        (see Source::soundStartSeconds). Clears undo history. */
    void setSource(const juce::File& file, double lengthSeconds, double soundStartSeconds = 0.0);

    /** The current state, for saving. */
    ProjectState getProjectState() const { return state; }

    /** Replace everything with a loaded project. Clears undo history; clips are sorted. The caller is
        responsible for the source audio. */
    void loadProjectState(const ProjectState& project);

    // --- sources ------------------------------------------------------------------------------
    const std::vector<Source>& getSources() const noexcept { return state.sources; }
    const Source* findSource(const juce::Uuid& id) const;
    /** The first source; it defines bar 1 of the project grid. nullptr in an empty edit. */
    const Source* getPrimarySource() const noexcept;
    bool hasSource() const noexcept { return !state.sources.empty(); }

    /** Set a source's own tempo and bar 1. If it is the primary source and the project grid is still
        that source's grid (getSourceGrid), the project grid follows it as well, as with setBeatGrid.
        Otherwise the project grid is left alone and a track holding one untouched clip of the source is
        laid out again with the clip's bar 1 kept on its bar. */
    void setSourceGrid(const juce::Uuid& sourceId, double bpm, double firstBeatSeconds);
    /** A source's grid: its own tempo and bar 1 if its tempo is known (bpm > 0). A source of unknown
        tempo uses the project tempo; the primary one also takes the project grid's bar 1, which is
        where bar 1 is in the first source. */
    BeatGrid getSourceGrid(const Source& source) const { return sourceGridIn(state, source); }
    /** Set a source's detected key and how sure the detection is (0..1); nullopt clears it. Undoable
        ("Detect Key"); nothing else changes. */
    void setSourceKey(const juce::Uuid& sourceId, std::optional<SourceKey> key, double confidence);

    // --- original and restored versions (issue #90) -------------------------------------------
    /** Put a restored version of a source's audio in its place, as one undo step ("Restore Audio"):
        a new Source for `file` (`lengthSeconds` long; the restored render of the original, sample for
        sample) with the tempo, bar 1, sound start and key of the version the clips play now,
        Source::restoredFrom set to the original and `settings` (dsp::RestorationSettings as a tree)
        kept with it. Every clip playing the original or an earlier restored version of it plays the
        new one instead, at the same positions (a clip past the end of a shorter file is cut to it).
        An earlier restored version is replaced. The original stays in the edit, unused, so
        useSourceVersion() can switch back. `sourceId` may be the original or a restored version.
        Returns the new source's id, or a null id if the source doesn't exist or `lengthSeconds` is
        not positive. */
    juce::Uuid useRestoredAudio(const juce::Uuid& sourceId, const juce::File& file, double lengthSeconds,
                                const juce::ValueTree& settings);
    /** Switch every clip playing either version of `sourceId`'s audio (the original or its restored
        version) to the original (`restored` false, "Use Original") or to the restored version ("Use
        Restored"), as one undo step. The tempo, bar 1 and key go with the clips, so a grid set on one
        version carries over. Returns true if any clip changed. */
    bool useSourceVersion(const juce::Uuid& sourceId, bool restored);
    /** The original of `sourceId`: itself for an ordinary file, the source it was restored from for a
        restored version (itself if that is gone). nullptr if `sourceId` doesn't exist. */
    const Source* findOriginalSource(const juce::Uuid& sourceId) const;
    /** The restored version of `sourceId`'s original, or nullptr if there is none. */
    const Source* findRestoredSource(const juce::Uuid& sourceId) const;
    /** True if any clip plays the restored version of `sourceId`'s audio. */
    bool isUsingRestored(const juce::Uuid& sourceId) const;

    // --- tracks -------------------------------------------------------------------------------
    const std::vector<Track>& getTracks() const noexcept { return state.tracks; }
    const Track* findTrack(const juce::Uuid& id) const;
    std::optional<int> indexOfTrack(const juce::Uuid& id) const;
    /** The track holding a clip. */
    const Track* findTrackOfClip(const juce::Uuid& clipId) const;

    /** Add a track playing `file` (one clip over the whole file). `fileGrid` is the file's own tempo
        and bar 1 if known. The clip's bar 1 lands on `downbeatAtBeats` if given, otherwise on the
        first bar line it fits. An empty edit starts from this file, like setSource but undoable.
        `soundStartSeconds` is where the file's sound starts (see Source::soundStartSeconds).
        Returns the new track's id. */
    juce::Uuid addTrackWithFile(const juce::File& file, double lengthSeconds,
                                std::optional<BeatGrid> fileGrid = std::nullopt,
                                std::optional<double> downbeatAtBeats = std::nullopt,
                                std::optional<int> insertIndex = std::nullopt, double soundStartSeconds = 0.0);
    /** Add an empty track. Returns its id. */
    juce::Uuid addTrack(const juce::String& name = {}, std::optional<int> insertIndex = std::nullopt);
    /** Remove a track and its clips. Sources no clip uses any more are removed too. */
    void removeTrack(const juce::Uuid& id);
    void moveTrack(const juce::Uuid& id, int newIndex);
    /** Move every clip of track `fromId` onto track `intoId` at the same timeline positions (they
        overwrite what they land on), give them `intoId`'s colour and remove `fromId`. If `intoId` still
        has its automatic name ("Track 2") it takes `fromId`'s name. Used to put a dropped file on an
        empty track: add it on a new track, then merge that into the empty one. */
    void mergeTrackInto(const juce::Uuid& fromId, const juce::Uuid& intoId);
    /** Put stems of a track's audio on new tracks straight below it, one per stem, as one undo step.
        Each stem becomes a new Source with the bpm, bar 1 and sound start of the source the track's
        clips play, and its track gets a copy of every clip of the original track: the same positions,
        source ranges, gain and fades, playing the stem instead. So the stems line up with the original
        to the sample. Stems with no length are skipped. Returns the new tracks' ids, in order (empty
        if the track doesn't exist). */
    std::vector<juce::Uuid> addTracksMirroring(const juce::Uuid& trackId, const std::vector<StemFile>& stems);
    /** True for the names addTrack gives tracks it isn't given a name for ("Track 3"). */
    static bool isAutomaticTrackName(const juce::String& name);

    void setTrackName(const juce::Uuid& id, const juce::String& name);
    void setTrackColour(const juce::Uuid& id, juce::Colour colour);
    void setTrackVolume(const juce::Uuid& id, float volumeDb);
    void setTrackPan(const juce::Uuid& id, float pan);
    void setTrackMuted(const juce::Uuid& id, bool muted);
    /** Solo a track; with `exclusive`, every other track is unsoloed (Ableton's Cmd-click). */
    void setTrackSoloed(const juce::Uuid& id, bool soloed, bool exclusive = false);

    /** True if a track should be heard, given every track's mute and solo state. */
    static bool isAudible(const Track& track, const std::vector<Track>& allTracks) noexcept;

    // --- master -------------------------------------------------------------------------------
    const MasterMix& getMaster() const noexcept { return state.master; }
    /** Set the master volume (applied to the mix of every track), limited to the TrackMix volume
        range. Undoable. */
    void setMasterVolume(float volumeDb);
    /** The A/B switch: bypass the master chain ("Original") or not ("Mastered"). Undoable. */
    void setMasterChainBypassed(bool bypassed);

    // --- devices (effect chains on every track and the master) --------------------------------
    /** A track's chain or the master's, or nullptr for an unknown track. */
    const EffectChainState* getChain(const ChainTarget& target) const noexcept;
    /** Add a device of type `typeId` with `state` (an `Effect` tree, or invalid for the defaults) at
        `index` (default: the end; clamped). Returns the new slot's id, or a null id if the track
        doesn't exist. Undoable ("Add Device"). */
    juce::Uuid addDevice(const ChainTarget& target, const juce::String& typeId, const juce::ValueTree& state = {},
                         std::optional<int> index = std::nullopt);
    void removeDevice(const ChainTarget& target, const juce::Uuid& slotId);
    /** Move a device to `newIndex` (clamped) in its chain. */
    void moveDevice(const ChainTarget& target, const juce::Uuid& slotId, int newIndex);
    /** Switch a device on or off. */
    void setDeviceEnabled(const ChainTarget& target, const juce::Uuid& slotId, bool enabled);
    /** Store a device's new settings (its `Effect` tree; a copy is kept). Wrap a knob drag in
        beginGesture()/endGesture() so it is one undo step. */
    void setDeviceState(const ChainTarget& target, const juce::Uuid& slotId, const juce::ValueTree& state);
    /** Replace a whole chain (a preset, the mastering assistant's suggestion) as one undo step named
        `actionName`. Slots without an id get one. */
    void setChain(const ChainTarget& target, const EffectChainState& chain,
                  const juce::String& actionName = "Change Devices");

    // --- grid ---------------------------------------------------------------------------------
    const BeatGrid& getBeatGrid() const noexcept { return state.grid; }
    /** Set the project tempo, time signature and bar 1. Sources keep their own tempo and bar 1. A single
        untouched clip is laid out again (from its source's grid, see getSourceGrid). Otherwise warped
        clips keep their positions and lengths in beats (they follow the tempo) and unwarped clips keep
        their positions in seconds; where that makes a clip run into the next on its track it is cut
        back. The loop keeps its place in beats if every clip is warped, in seconds otherwise. */
    void setBeatGrid(const BeatGrid& grid);
    void setBpm(double bpm);
    void setFirstBeatSeconds(double seconds);
    /** Seconds of timeline per beat. For seconds of a clip's audio use the clip timing below. */
    double secondsPerBeat() const noexcept { return state.grid.secondsPerBeat(); }

    // --- clips --------------------------------------------------------------------------------
    /** Finds a clip on any track. */
    const Clip* findClip(const juce::Uuid& id) const;
    /** The clip covering a timeline position on a track, if any. */
    const Clip* clipAt(int trackIndex, double beat) const;
    /** The source a clip plays, or nullptr. */
    const Source* findSourceOfClip(const Clip& clip) const { return findSource(clip.sourceId); }

    // Clip timing: every mapping between a clip's source seconds and timeline beats goes through
    // ClipTiming (these are shortcuts to it).
    ClipTiming getClipTiming() const noexcept { return ClipTiming(state.grid); }
    double getClipLengthBeats(const Clip& c) const noexcept { return getClipTiming().lengthBeats(c); }
    double getClipEndBeats(const Clip& c) const noexcept { return getClipTiming().endBeats(c); }
    BeatRange getClipRange(const Clip& c) const noexcept { return {c.timelineStartBeats, getClipEndBeats(c)}; }
    /** A fade's length in timeline beats. */
    double getFadeBeats(const Clip& c, FadeEdge edge) const noexcept
    {
        return getClipTiming().sourceSecondsToBeats(c, c.fade(edge).seconds);
    }
    /** Seconds of the clip's source audio played per timeline beat. */
    double clipSourceSecondsPerBeat(const Clip& c) const noexcept { return getClipTiming().sourceSecondsPerBeat(c); }
    /** The position in the clip's source (seconds) that plays at a timeline beat. */
    double clipBeatToSourceSeconds(const Clip& c, double beat) const noexcept
    {
        return getClipTiming().beatToSourceSeconds(c, beat);
    }
    /** The timeline beat at which a position in the clip's source would play. */
    double sourceSecondsToClipBeat(const Clip& c, double sourceSeconds) const noexcept
    {
        return getClipTiming().sourceSecondsToBeat(c, sourceSeconds);
    }
    /** End of the last clip on any track, in beats. */
    double getLengthBeats() const noexcept;

    /** Split clips on every track at `beat`. Returns the new right-hand clips' ids. */
    juce::Array<juce::Uuid> splitAt(double beat);
    /** Split clips at `beat` on the given tracks only (e.g. a clip's own Split command). Returns the
        new right-hand clips' ids. */
    juce::Array<juce::Uuid> splitAt(double beat, const juce::Array<juce::Uuid>& trackIds);
    /** Split every clip that crosses either edge of the range (Ableton Cmd+E with a selection). */
    void splitRange(BeatRange range);
    /** Split the clips crossing either edge of the range on the given tracks only. */
    void splitRange(BeatRange range, const juce::Array<juce::Uuid>& trackIds);

    void deleteClips(const juce::Array<juce::Uuid>& ids);
    /** Clear audio inside the range on every track, leaving a gap. */
    void clearRange(BeatRange range);
    /** Remove the range and pull everything after it left (Ableton "Delete Time"). */
    void deleteTime(BeatRange range);
    /** Insert a copy of the range straight after it, pushing later material right
        (Ableton "Duplicate Time"). */
    void duplicateTime(BeatRange range);
    /** Copy the range straight after itself on the given tracks only, overwriting what is there
        (Ableton "Duplicate" with a time selection). Other tracks and later material don't move, so
        everything stays in time. Returns the copies' ids. */
    juce::Array<juce::Uuid> duplicateRange(BeatRange range, const juce::Array<juce::Uuid>& trackIds);
    /** Insert silence at `range.start`, pushing later material right (Ableton "Insert Silence"). */
    void insertSilence(BeatRange range);

    /** Move a clip; it overwrites whatever it lands on. */
    void moveClip(const juce::Uuid& id, double newStartBeats);
    /** Move clips by the same offset in time and in tracks, keeping their spacing. They overwrite what
        they land on (with PlaceMode::crossfade, overlapped edges become crossfades). The track offset
        is limited so every clip stays on an existing track. */
    void moveClips(const juce::Array<juce::Uuid>& ids, double deltaBeats, int trackDelta = 0,
                   PlaceMode mode = PlaceMode::overwrite);
    /** Copy clips by an offset (Alt-drag). Copies get new ids and overwrite what they land on (see
        PlaceMode); the originals stay put unless a copy lands on them. Returns the copies' ids. */
    juce::Array<juce::Uuid> copyClips(const juce::Array<juce::Uuid>& ids, double deltaBeats, int trackDelta = 0,
                                      PlaceMode mode = PlaceMode::overwrite);

    /** Trim the left edge to a new timeline position (the audio under it stays put). */
    void trimClipStart(const juce::Uuid& id, double newStartBeats);
    /** Trim the right edge to a new timeline position. */
    void trimClipEnd(const juce::Uuid& id, double newEndBeats);
    /** Set which part of the source a clip plays, keeping its timeline start. */
    void setClipSourceRange(const juce::Uuid& id, double sourceStartSeconds, double sourceEndSeconds);

    /** Set the length of a clip's fade-in or fade-out, in seconds of its audio. It is limited to
        what the clip has left after its other fade. At a boundary with a touching clip the fade
        becomes (part of) a crossfade. */
    void setClipFade(const juce::Uuid& id, FadeEdge edge, double seconds);
    /** Set the curve of a clip's fade-in or fade-out. */
    void setClipFadeCurve(const juce::Uuid& id, FadeEdge edge, FadeCurve curve);
    /** Remove both of a clip's fades. */
    void removeClipFades(const juce::Uuid& id);

    void setClipGain(const juce::Uuid& id, float gainDb);
    void setClipName(const juce::Uuid& id, const juce::String& name);
    void setClipColour(const juce::Uuid& id, juce::Colour colour);

    // --- warp and pitch (issues #32 and #33) --------------------------------------------------
    /** Warp a clip to the project tempo or let it play at its source's speed (see ClipTiming). The
        clip keeps its start and source range, so its length in beats changes; if it then runs into
        the next clip on its track it is cut back there. A clip of a source with no known tempo can
        be warped, but plays at source speed until the tempo is known. Undoable. */
    void setClipWarp(const juce::Uuid& id, bool warp);
    /** Replace a clip's warp markers (issue #34). They are sorted, and anchors that don't move forward
        in both source time and beats (by WarpMarkers' minimum gaps) are dropped. Undoable. */
    void setClipWarpMarkers(const juce::Uuid& id, std::vector<WarpMarker> markers);

    // --- warp markers (issue #34) ----------------------------------------------------------------
    // Markers stay strictly increasing in both source seconds and beats (see WarpMarkers): an edit that
    // would cross or touch a neighbour is limited short of it, or rejected. They only act while the
    // clip is warped. Each is undoable; wrap a drag in beginGesture()/endGesture().

    /** Add a warp marker to a warped clip at a position in its source (seconds), on the beat it plays
        on now, so nothing moves until it is dragged. A clip without markers at or beyond its edges first
        gets anchors there (WarpMarkers::addEdgeAnchors), so a drag stretches only between neighbours.
        Returns the new marker's index, or nullopt if the clip isn't warped or a marker is too close. */
    std::optional<int> addWarpMarker(const juce::Uuid& id, double sourceSeconds);
    /** Move marker `index` so it plays at `timelineBeat`; the audio either side stretches to fit (see
        WarpMarkers::beatForTimelinePosition). It stops short of its neighbours, and a marker the clip's
        start pins doesn't move. A longer clip is cut back at the next clip on its track. */
    void moveWarpMarkerToBeat(const juce::Uuid& id, int index, double timelineBeat);
    /** Move the position in the source under marker `index` (Alt-drag): its beat stays, so the audio
        slides under it. Limited to between its neighbours. */
    void moveWarpMarkerSource(const juce::Uuid& id, int index, double sourceSeconds);
    /** Remove marker `index`. */
    void removeWarpMarker(const juce::Uuid& id, int index);
    /** Remove every marker of a clip: it goes back to a constant stretch from its source's tempo. */
    void clearWarpMarkers(const juce::Uuid& id);
    /** "Auto-Warp from Beats": lock a drifting recording (a live drummer, vinyl speed drift) to the
        grid. `beatTimes` are the clip's source's detected beats, in source seconds, following its drift
        (dsp::analysis::TrackAnalysis::trackedBeatTimes). The clip is warped and its markers replaced:
        one every `beatsPerMarker` detected beats (4: a bar; 1: every beat, for heavy drift), counted
        from the beat nearest its source's bar 1, each on its whole beat, plus anchors at the clip's
        edges (WarpMarkers::markersFromBeats). The clip then moves by less than half a beat so the beats
        land on the project grid. Needs the source's tempo. Returns how many markers were placed (0:
        nothing changed). */
    int autoWarpClip(const juce::Uuid& id, const std::vector<double>& beatTimes, int beatsPerMarker = 4);
    /** Transpose a clip by whole semitones, limited to +/- Clip::maxTransposeSemitones. Undoable. */
    void setClipTranspose(const juce::Uuid& id, int semitones);
    /** Fine-tune a clip's pitch in cents, limited to +/- Clip::maxCents. Undoable. */
    void setClipCents(const juce::Uuid& id, int cents);
    /** Keep (or shift) the formants of a transposed clip. Undoable. */
    void setClipPreserveFormants(const juce::Uuid& id, bool preserve);

    // --- clipboard ----------------------------------------------------------------------------
    /** The material inside `range` on every track (clips are cut at its edges). */
    ClipboardContent copyTime(BeatRange range) const;
    /** Whole clips, positioned relative to the earliest one and the first track holding one. */
    ClipboardContent copySelectedClips(const juce::Array<juce::Uuid>& ids) const;
    /** Paste at `atBeats`, onto `trackIndex` (default: the track it was copied from) and the tracks
        below it, overwriting whatever is under the pasted span. Material for tracks past the last one
        is dropped. Returns the new clips' ids. */
    juce::Array<juce::Uuid> paste(const ClipboardContent& content, double atBeats,
                                  std::optional<int> trackIndex = std::nullopt);

    // --- loop ---------------------------------------------------------------------------------
    const LoopRegion& getLoop() const noexcept { return state.loop; }
    void setLoop(const LoopRegion& loop);
    void setLoopEnabled(bool enabled);

    // --- single-track view (temporary) --------------------------------------------------------
    // Used by code written before multitrack; removed once the engine and UI handle tracks.
    /** The primary source's file. */
    juce::File getSourceFile() const;
    double getSourceLengthSeconds() const noexcept;
    /** The first track's clips. */
    const std::vector<Clip>& getClips() const noexcept;
    const Clip* clipAt(double beat) const { return clipAt(0, beat); }

    // --- undo ---------------------------------------------------------------------------------
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    bool undo() { return undoManager.undo(); }
    bool redo() { return undoManager.redo(); }

    void beginGesture(const juce::String& name);
    void endGesture();

    static constexpr double epsilon = 1.0e-9;

private:
    using State = ProjectState;
    class SnapshotAction;

    /** Apply a change to a copy of the state and record it as an undoable step. */
    void modify(const juce::String& actionName, const std::function<void(State&)>& change);
    void restore(const State& s);
    void notify();

    // Pure helpers operating on a clip list.
    static void sortClips(std::vector<Clip>&);
    static std::optional<size_t> splitClipsAt(std::vector<Clip>&, double beat, const ClipTiming&);
    static void removeRange(std::vector<Clip>&, BeatRange, const ClipTiming&);
    static void shiftFrom(std::vector<Clip>&, double fromBeat, double delta);
    static std::vector<Clip> copyRange(const std::vector<Clip>&, BeatRange, const ClipTiming&);

    // Helpers operating on a whole state.
    static Clip* findClipIn(State&, const juce::Uuid& id, int* trackIndex = nullptr);
    static juce::Array<juce::Uuid> placeClips(State&, const juce::Array<juce::Uuid>& ids, double deltaBeats,
                                              int trackDelta, bool keepOriginals, PlaceMode mode);
    /** Removes sources no clip plays, except the other version of a source a clip plays (an
        original kept for "Use Original", or a restored version kept for "Use Restored"). */
    static void removeUnusedSources(State&);
    /** The original of a source in `s` (see findOriginalSource); a null id if it doesn't exist. */
    static juce::Uuid originalIdIn(const State&, const juce::Uuid& sourceId);
    static BeatGrid sourceGridIn(const State&, const Source&);
    /** True if the edit is one track holding its primary source's untouched first clip. */
    static bool isSingleUntouched(const State&);
    /** Set the project grid; see setBeatGrid. `relayoutSingle` is isSingleUntouched() before the change. */
    static void applyProjectGrid(State&, const BeatGrid& grid, bool relayoutSingle);
    static Track makeTrack(const State&, const juce::String& name);
    /** The chain `target` names in `s`, or nullptr for an unknown track. */
    static EffectChainState* chainIn(State& s, const ChainTarget& target);
    /** A warp-marker change: runs `change` on the clip (with the project's timing) as one undoable
        step, then keeps its track in order (a clip that got longer is cut back at the next one). */
    void changeWarpMarkers(const juce::Uuid& id, const juce::String& actionName,
                           const std::function<void(Clip&, const ClipTiming&)>& change);

    State state;

    juce::UndoManager undoManager{0, 100};
    int gestureDepth = 0;
    juce::ListenerList<Listener> listeners;
};

/** Colours given to new tracks and clips, in order. */
juce::Colour clipColourForIndex(int index);

} // namespace gedit::model
