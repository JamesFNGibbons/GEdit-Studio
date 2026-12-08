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

#include "Edit.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace gedit::model
{

namespace
{
constexpr double eps = Edit::epsilon;
constexpr double minClipBeats = ClipTiming::minLengthBeats;

/** A file's own beat length and bar 1, as used to lay out its first clip. A file of unknown tempo
    counts its beats at the project tempo; the primary one also takes the project grid's bar 1 (see
    Edit::getSourceGrid). */
struct FileBeats
{
    double secondsPerBeat = 0.5;
    double firstBeatSeconds = 0.0;
    /** The beat length that tells an untouched first clip from an edited one (see isUntouched). */
    double untouchedSecondsPerBeat = 0.5;
};

FileBeats fileBeatsOf(const Source& source, bool isPrimary, const BeatGrid& project)
{
    if (source.bpm > 0.0)
        return {60.0 / source.bpm, source.firstBeatSeconds, 60.0 / source.bpm};
    if (isPrimary)
        return {project.secondsPerBeat(), project.getFirstBeatSeconds(), project.secondsPerBeat()};
    return {project.secondsPerBeat(), source.firstBeatSeconds, 0.5};
}

/** Sound starting at most this long before bar 1 doesn't make a pickup beat: it is the first
    milliseconds of the downbeat itself (a kick's attack begins a little before the detected beat). */
constexpr double pickupToleranceSeconds = 0.03;

/** The first clip for a file: it starts on the earliest beat line in the file that isn't in the
    silence before the sound starts, and the file's bar 1 lands on `downbeatAt` (beats) or, by default,
    on the first bar line of the timeline it fits on. So a file whose music starts on bar 1 after a
    silent lead-in puts its bar 1 (and so its phrases) on the timeline's bar 1, while a pickup that
    has sound in it is kept and pushes bar 1 to the next bar line.

    A downbeat slightly before the file starts (tempo detection can put it a few ms early) keeps the
    audio from 0 and places it just after the bar line, rather than skipping the first beat. */
Clip makeInitialClip(const Source& source, const FileBeats& file, const BeatGrid& grid,
                     std::optional<double> downbeatAt = std::nullopt, bool warp = false)
{
    const ClipTiming timing(grid);
    Clip c;
    c.sourceId = source.id;
    c.sourceBpm = source.bpm;
    c.warp = warp;
    c.name = source.file.getFileNameWithoutExtension();

    const auto fileSpb = file.secondsPerBeat;
    const auto firstBeat = file.firstBeatSeconds;
    auto beatsBeforeDownbeat = firstBeat < 0.0 ? 0.0 : std::floor(firstBeat / fileSpb + eps);

    // Only the beats before bar 1 that hold sound.
    const auto pickupSeconds = firstBeat - juce::jmax(0.0, source.soundStartSeconds) - pickupToleranceSeconds;
    const auto pickupBeats = pickupSeconds > 0.0 ? std::ceil(pickupSeconds / fileSpb - eps) : 0.0;
    beatsBeforeDownbeat = juce::jmin(beatsBeforeDownbeat, pickupBeats);

    auto sourceStart = juce::jmax(0.0, firstBeat - beatsBeforeDownbeat * fileSpb);

    // Timeline beats from the clip's start to the file's bar 1 (through the clip's timing: at the file's own
    // speed, or stretched to the project tempo when warped).
    const auto toDownbeat = timing.sourceSecondsToBeats(c, firstBeat - sourceStart);
    const auto bpb = static_cast<double>(grid.getBeatsPerBar());
    const auto downbeat = downbeatAt ? *downbeatAt : bpb * std::ceil(toDownbeat / bpb - eps);

    auto start = downbeat - toDownbeat;
    if (start < 0.0)
    {
        sourceStart += timing.beatsToSourceSeconds(c, -start);
        start = 0.0;
    }

    c.sourceStartSeconds = juce::jmin(sourceStart, source.lengthSeconds);
    c.sourceEndSeconds = source.lengthSeconds;
    c.timelineStartBeats = start;
    return c;
}

/** True if the track holds exactly the clip a file was first given (nothing has been edited). */
bool isUntouched(const Track& track, const Source& source, const FileBeats& file)
{
    if (track.clips.size() != 1)
        return false;
    const auto& c = track.clips.front();
    const auto fileSpb = file.untouchedSecondsPerBeat;
    return c.sourceId == source.id && std::abs(c.sourceEndSeconds - source.lengthSeconds) < 1.0e-6 &&
           c.sourceStartSeconds < juce::jmax(0.0, source.soundStartSeconds) + juce::jmax(fileSpb, 2.0) + eps;
}

/** Re-lay out a track's single untouched clip, keeping its identity and settings. */
void relayout(Track& track, const Source& source, const FileBeats& file, const BeatGrid& grid,
              std::optional<double> downbeatAt = {})
{
    auto& old = track.clips.front();
    auto clip = makeInitialClip(source, file, grid, downbeatAt, old.warp);
    clip.id = old.id;
    clip.warpMarkers = old.warpMarkers;
    clip.transposeSemitones = old.transposeSemitones;
    clip.cents = old.cents;
    clip.preserveFormants = old.preserveFormants;
    clip.name = old.name;
    clip.colour = old.colour;
    clip.gainDb = old.gainDb;
    clip.fadeIn = old.fadeIn;
    clip.fadeOut = old.fadeOut;
    old = clip;
}

/** Copies every source's tempo into the clips playing it (Clip::sourceBpm), which their timing needs
    when they are warped. */
void syncClipTempos(const std::vector<Source>& sources, std::vector<Track>& tracks)
{
    for (auto& t : tracks)
        for (auto& c : t.clips)
        {
            const auto it =
                std::find_if(sources.begin(), sources.end(), [&](const Source& src) { return src.id == c.sourceId; });
            c.sourceBpm = it != sources.end() ? it->bpm : 0.0;
        }
}

/** Where the project tempo or a clip's warp changed clip lengths, a clip running into the next one on
    its track (sorted) is cut back to where that one starts, so clips never overlap. */
void trimOverlaps(std::vector<Clip>& clips, const ClipTiming& timing)
{
    for (size_t i = 1; i < clips.size(); ++i)
    {
        auto& prev = clips[i - 1];
        const auto next = clips[i].timelineStartBeats;
        if (timing.endBeats(prev) > next + eps)
            prev = timing.withEndTrimmed(prev, next, prev.sourceEndSeconds);
    }
}
} // namespace

juce::Colour clipColourForIndex(int index)
{
    static const juce::uint32 palette[] = {0xff5ec8c1, 0xffffb35c, 0xfff07c8c, 0xff9b8cf2,
                                           0xff8fd16b, 0xff5aa9f0, 0xfff2d35e, 0xffe58ad8};
    constexpr int n = static_cast<int>(std::size(palette));
    return juce::Colour(palette[((index % n) + n) % n]);
}

// =============================================================================================
class Edit::SnapshotAction : public juce::UndoableAction
{
public:
    SnapshotAction(Edit& e, State b, State a) : edit(e), before(std::move(b)), after(std::move(a)) {}

    bool perform() override
    {
        edit.restore(after);
        return true;
    }

    bool undo() override
    {
        edit.restore(before);
        return true;
    }

    int getSizeInUnits() override { return countClips(before) + countClips(after) + 1; }

    juce::UndoableAction* createCoalescedAction(juce::UndoableAction* next) override
    {
        if (auto* n = dynamic_cast<SnapshotAction*>(next); n != nullptr && &n->edit == &edit)
            return new SnapshotAction(edit, before, n->after);
        return nullptr;
    }

private:
    static int countClips(const State& s)
    {
        int n = 0;
        for (const auto& t : s.tracks)
            n += static_cast<int>(t.clips.size());
        return n;
    }

    Edit& edit;
    State before, after;
};

// =============================================================================================
void Edit::modify(const juce::String& actionName, const std::function<void(State&)>& change)
{
    State next = state;
    change(next);
    // A warped clip's timing needs its source's tempo, which may just have changed.
    syncClipTempos(next.sources, next.tracks);
    for (auto& t : next.tracks)
    {
        sortClips(t.clips);
        // Every change that alters a clip's length (trim, split, region change...) keeps its fades inside it.
        for (auto& c : t.clips)
            c.clampFades();
    }

    if (next == state)
        return;

    if (gestureDepth == 0)
        undoManager.beginNewTransaction(actionName);

    undoManager.perform(new SnapshotAction(*this, state, std::move(next)), actionName);
}

void Edit::restore(const State& s)
{
    state = s;
    notify();
}

void Edit::notify() { listeners.call(&Listener::editChanged); }

void Edit::beginGesture(const juce::String& name)
{
    if (gestureDepth++ == 0)
        undoManager.beginNewTransaction(name);
}

void Edit::endGesture() { gestureDepth = juce::jmax(0, gestureDepth - 1); }

// --- project --------------------------------------------------------------------------------
void Edit::setSource(const juce::File& file, double lengthSeconds, double soundStartSeconds)
{
    state = {};
    if (lengthSeconds > 0.0)
    {
        // The file's own tempo isn't known yet: it plays on the project grid until it is.
        Source source{juce::Uuid(), file, lengthSeconds, 0.0, 0.0, soundStartSeconds};
        auto track = makeTrack(state, file.getFileNameWithoutExtension());
        auto clip = makeInitialClip(source, fileBeatsOf(source, true, state.grid), state.grid);
        clip.colour = track.colour;
        track.clips.push_back(clip);
        state.sources.push_back(source);
        state.tracks.push_back(track);
    }

    undoManager.clearUndoHistory();
    notify();
}

void Edit::loadProjectState(const ProjectState& project)
{
    state = project;
    syncClipTempos(state.sources, state.tracks);
    for (auto& t : state.tracks)
    {
        sortClips(t.clips);
        for (auto& c : t.clips)
            c.clampFades();
    }

    undoManager.clearUndoHistory();
    notify();
}

// --- sources --------------------------------------------------------------------------------
const Source* Edit::findSource(const juce::Uuid& id) const
{
    for (const auto& s : state.sources)
        if (s.id == id)
            return &s;
    return nullptr;
}

const Source* Edit::getPrimarySource() const noexcept
{
    return state.sources.empty() ? nullptr : &state.sources.front();
}

BeatGrid Edit::sourceGridIn(const State& s, const Source& source)
{
    if (source.bpm > 0.0)
        return BeatGrid(source.bpm, source.firstBeatSeconds, s.grid.getBeatsPerBar());
    const bool isPrimary = !s.sources.empty() && s.sources.front().id == source.id;
    return BeatGrid(s.grid.getBpm(), isPrimary ? s.grid.getFirstBeatSeconds() : source.firstBeatSeconds,
                    s.grid.getBeatsPerBar());
}

void Edit::setSourceGrid(const juce::Uuid& sourceId, double bpm, double firstBeatSeconds)
{
    const auto* primary = getPrimarySource();
    const bool isPrimary = primary != nullptr && primary->id == sourceId;

    // The project follows its first file while it still has that file's grid (or the file's tempo isn't
    // known): the file's new grid becomes the project's too, in the same undo step.
    if (isPrimary && sourceGridIn(state, *primary) == state.grid)
    {
        modify("Change Grid",
               [&](State& s)
               {
                   const bool relayoutSingle = isSingleUntouched(s);
                   const BeatGrid grid(bpm, firstBeatSeconds, s.grid.getBeatsPerBar());
                   s.sources.front().bpm = grid.getBpm();
                   s.sources.front().firstBeatSeconds = grid.getFirstBeatSeconds();
                   applyProjectGrid(s, grid, relayoutSingle);
               });
        return;
    }

    modify("Change Source Grid",
           [&](State& s)
           {
               auto it = std::find_if(s.sources.begin(), s.sources.end(),
                                      [&](const Source& src) { return src.id == sourceId; });
               if (it == s.sources.end())
                   return;

               const auto old = *it;
               const auto oldBeats = fileBeatsOf(old, isPrimary, s.grid);
               it->bpm = bpm;
               it->firstBeatSeconds = firstBeatSeconds;
               const auto newBeats = fileBeatsOf(*it, isPrimary, s.grid);

               // Keep an untouched clip's bar 1 on the bar it was on.
               const ClipTiming timing(s.grid);
               const auto bpb = static_cast<double>(s.grid.getBeatsPerBar());
               for (auto& t : s.tracks)
               {
                   if (!isUntouched(t, old, oldBeats))
                       continue;
                   const auto& c = t.clips.front();
                   const auto downbeat = timing.sourceSecondsToBeat(c, oldBeats.firstBeatSeconds);
                   relayout(t, *it, newBeats, s.grid, juce::jmax(0.0, bpb * std::round(downbeat / bpb)));
               }
           });
}

void Edit::setSourceKey(const juce::Uuid& sourceId, std::optional<SourceKey> key, double confidence)
{
    modify("Detect Key",
           [&](State& s)
           {
               for (auto& src : s.sources)
               {
                   if (src.id != sourceId)
                       continue;
                   src.key = key;
                   // Three decimals are plenty, and they survive a save and load exactly.
                   src.keyConfidence = key ? std::round(juce::jlimit(0.0, 1.0, confidence) * 1000.0) / 1000.0 : 0.0;
               }
           });
}

// --- original and restored versions -----------------------------------------------------------
juce::Uuid Edit::originalIdIn(const State& s, const juce::Uuid& sourceId)
{
    const auto it =
        std::find_if(s.sources.begin(), s.sources.end(), [&](const Source& src) { return src.id == sourceId; });
    if (it == s.sources.end())
        return juce::Uuid::null();
    if (it->isRestored() &&
        std::any_of(s.sources.begin(), s.sources.end(), [&](const Source& src) { return src.id == it->restoredFrom; }))
        return it->restoredFrom;
    return it->id;
}

const Source* Edit::findOriginalSource(const juce::Uuid& sourceId) const
{
    return findSource(originalIdIn(state, sourceId));
}

const Source* Edit::findRestoredSource(const juce::Uuid& sourceId) const
{
    const auto originalId = originalIdIn(state, sourceId);
    if (originalId.isNull())
        return nullptr;
    for (const auto& src : state.sources)
        if (src.restoredFrom == originalId)
            return &src;
    return nullptr;
}

bool Edit::isUsingRestored(const juce::Uuid& sourceId) const
{
    const auto* restored = findRestoredSource(sourceId);
    if (restored == nullptr)
        return false;
    for (const auto& t : state.tracks)
        for (const auto& c : t.clips)
            if (c.sourceId == restored->id)
                return true;
    return false;
}

juce::Uuid Edit::useRestoredAudio(const juce::Uuid& sourceId, const juce::File& file, double lengthSeconds,
                                  const juce::ValueTree& settings)
{
    juce::Uuid added = juce::Uuid::null();
    if (!(lengthSeconds > 0.0) || findSource(sourceId) == nullptr)
        return added;

    modify("Restore Audio",
           [&](State& s)
           {
               added = juce::Uuid::null();
               const auto originalId = originalIdIn(s, sourceId);
               const auto current = std::find_if(s.sources.begin(), s.sources.end(),
                                                 [&](const Source& src) { return src.id == sourceId; });
               if (originalId.isNull() || current == s.sources.end())
                   return;

               // The version the clips play now gives the tempo, bar 1 and key (they may have been
               // set since the original was added).
               Source restored = *current;
               restored.id = juce::Uuid();
               restored.file = file;
               restored.lengthSeconds = lengthSeconds;
               restored.restoredFrom = originalId;
               restored.restoration = StoredTree{settings.createCopy()};

               // An earlier restored version is replaced by this one.
               juce::Uuid previous = juce::Uuid::null();
               for (const auto& src : s.sources)
                   if (src.restoredFrom == originalId)
                       previous = src.id;

               for (auto& t : s.tracks)
                   for (auto& c : t.clips)
                   {
                       if (c.sourceId != originalId && (previous.isNull() || c.sourceId != previous))
                           continue;
                       const auto end = std::min(c.sourceEndSeconds, lengthSeconds);
                       if (end <= c.sourceStartSeconds)
                           continue; // a clip wholly past the restored file's end keeps the original
                       c.sourceId = restored.id;
                       c.sourceEndSeconds = end;
                   }

               if (!previous.isNull())
                   std::erase_if(s.sources, [&](const Source& src) { return src.id == previous; });
               s.sources.push_back(std::move(restored));
               added = s.sources.back().id;
           });
    return added;
}

bool Edit::useSourceVersion(const juce::Uuid& sourceId, bool restored)
{
    bool changed = false;
    modify(restored ? "Use Restored" : "Use Original",
           [&](State& s)
           {
               changed = false;
               const auto originalId = originalIdIn(s, sourceId);
               if (originalId.isNull())
                   return;
               const auto byId = [&](const juce::Uuid& id)
               {
                   return std::find_if(s.sources.begin(), s.sources.end(),
                                       [&](const Source& src) { return src.id == id; });
               };
               const auto version = std::find_if(s.sources.begin(), s.sources.end(),
                                                 [&](const Source& src) { return src.restoredFrom == originalId; });
               const auto original = byId(originalId);
               if (version == s.sources.end() || original == s.sources.end())
                   return;

               const auto from = restored ? original : version;
               const auto to = restored ? version : original;
               const auto toId = to->id;
               const auto fromId = from->id;
               const auto toLength = to->lengthSeconds;
               for (auto& t : s.tracks)
                   for (auto& c : t.clips)
                   {
                       if (c.sourceId != fromId)
                           continue;
                       const auto end = std::min(c.sourceEndSeconds, toLength);
                       if (end <= c.sourceStartSeconds)
                           continue;
                       c.sourceId = toId;
                       c.sourceEndSeconds = end;
                       changed = true;
                   }

               // The grid and key go with the clips: a tempo set on one version carries over.
               if (changed)
               {
                   to->bpm = from->bpm;
                   to->firstBeatSeconds = from->firstBeatSeconds;
                   to->key = from->key;
                   to->keyConfidence = from->keyConfidence;
               }
           });
    return changed;
}

void Edit::removeUnusedSources(State& s)
{
    const auto used = [&](const juce::Uuid& id)
    {
        for (const auto& t : s.tracks)
            for (const auto& c : t.clips)
                if (c.sourceId == id)
                    return true;
        return false;
    };

    // Decided before erasing anything: an original or restored version stays while the other is used.
    std::vector<juce::Uuid> keep;
    for (const auto& src : s.sources)
    {
        bool kept = used(src.id) || (src.isRestored() && used(src.restoredFrom));
        for (const auto& other : s.sources)
            kept = kept || (other.restoredFrom == src.id && used(other.id));
        if (kept)
            keep.push_back(src.id);
    }
    std::erase_if(s.sources,
                  [&](const Source& src) { return std::find(keep.begin(), keep.end(), src.id) == keep.end(); });

    // The grid's bar 1 follows whichever source is now first.
    if (!s.sources.empty())
        s.grid.setFirstBeatSeconds(s.sources.front().firstBeatSeconds);
}

// --- tracks ---------------------------------------------------------------------------------
const Track* Edit::findTrack(const juce::Uuid& id) const
{
    for (const auto& t : state.tracks)
        if (t.id == id)
            return &t;
    return nullptr;
}

std::optional<int> Edit::indexOfTrack(const juce::Uuid& id) const
{
    for (size_t i = 0; i < state.tracks.size(); ++i)
        if (state.tracks[i].id == id)
            return static_cast<int>(i);
    return std::nullopt;
}

const Track* Edit::findTrackOfClip(const juce::Uuid& clipId) const
{
    for (const auto& t : state.tracks)
        for (const auto& c : t.clips)
            if (c.id == clipId)
                return &t;
    return nullptr;
}

Track Edit::makeTrack(const State& s, const juce::String& name)
{
    Track t;
    t.name = name.isNotEmpty() ? name : "Track " + juce::String(s.tracks.size() + 1);
    t.colour = clipColourForIndex(static_cast<int>(s.tracks.size()));
    return t;
}

namespace
{
void insertTrack(std::vector<Track>& tracks, Track track, std::optional<int> index)
{
    const auto i = juce::jlimit(0, static_cast<int>(tracks.size()), index.value_or(static_cast<int>(tracks.size())));
    tracks.insert(tracks.begin() + i, std::move(track));
}
} // namespace

juce::Uuid Edit::addTrackWithFile(const juce::File& file, double lengthSeconds, std::optional<BeatGrid> fileGrid,
                                  std::optional<double> downbeatAtBeats, std::optional<int> insertIndex,
                                  double soundStartSeconds)
{
    juce::Uuid trackId;
    if (lengthSeconds <= 0.0)
        return trackId;

    modify("Add Track",
           [&](State& s)
           {
               Source source{juce::Uuid(), file, lengthSeconds, 0.0, 0.0, soundStartSeconds};
               const bool isFirst = s.sources.empty();
               if (fileGrid)
               {
                   source.bpm = fileGrid->getBpm();
                   source.firstBeatSeconds = fileGrid->getFirstBeatSeconds();
                   // A first file's known tempo and bar 1 become the project grid.
                   if (isFirst)
                       s.grid = *fileGrid;
               }
               s.sources.push_back(source);

               auto track = makeTrack(s, file.getFileNameWithoutExtension());
               auto clip = makeInitialClip(source, fileBeatsOf(source, isFirst, s.grid), s.grid, downbeatAtBeats);
               clip.colour = track.colour;
               track.clips.push_back(clip);
               trackId = track.id;
               insertTrack(s.tracks, std::move(track), insertIndex);
           });
    return trackId;
}

juce::Uuid Edit::addTrack(const juce::String& name, std::optional<int> insertIndex)
{
    juce::Uuid trackId;
    modify("Add Track",
           [&](State& s)
           {
               auto track = makeTrack(s, name);
               trackId = track.id;
               insertTrack(s.tracks, std::move(track), insertIndex);
           });
    return trackId;
}

std::vector<juce::Uuid> Edit::addTracksMirroring(const juce::Uuid& trackId, const std::vector<StemFile>& stems)
{
    std::vector<juce::Uuid> added;
    const auto index = indexOfTrack(trackId);
    if (!index)
        return added;

    modify(stems.size() == 1 ? "Add Stem" : "Add Stems",
           [&](State& s)
           {
               added.clear();
               const auto original = s.tracks[static_cast<size_t>(*index)];
               // The source the stems were separated from: the one the track's first clip plays.
               std::optional<Source> from;
               if (!original.clips.empty())
                   for (const auto& source : s.sources)
                       if (source.id == original.clips.front().sourceId)
                           from = source;

               auto insertAt = *index + 1;
               for (const auto& stem : stems)
               {
                   if (stem.lengthSeconds <= 0.0)
                       continue;
                   Source source{juce::Uuid(), stem.file, stem.lengthSeconds};
                   if (from)
                   {
                       source.bpm = from->bpm;
                       source.firstBeatSeconds = from->firstBeatSeconds;
                       source.soundStartSeconds = from->soundStartSeconds;
                   }

                   auto track = makeTrack(s, stem.name);
                   for (auto clip : original.clips)
                   {
                       clip.id = juce::Uuid();
                       clip.sourceId = source.id;
                       clip.colour = track.colour;
                       clip.name = stem.name;
                       // A stem a little shorter than the original (codec padding) plays what it has.
                       clip.sourceEndSeconds = std::min(clip.sourceEndSeconds, stem.lengthSeconds);
                       if (clip.getSourceLengthSeconds() > 0.0)
                           track.clips.push_back(clip);
                   }
                   // A stem no clip plays (the original track had none) leaves no source behind.
                   if (!track.clips.empty())
                       s.sources.push_back(source);
                   added.push_back(track.id);
                   insertTrack(s.tracks, std::move(track), insertAt++);
               }
           });
    return added;
}

void Edit::removeTrack(const juce::Uuid& id)
{
    modify("Delete Track",
           [&](State& s)
           {
               std::erase_if(s.tracks, [&](const Track& t) { return t.id == id; });
               removeUnusedSources(s);
           });
}

void Edit::moveTrack(const juce::Uuid& id, int newIndex)
{
    modify("Move Track",
           [&](State& s)
           {
               auto it = std::find_if(s.tracks.begin(), s.tracks.end(), [&](const Track& t) { return t.id == id; });
               if (it == s.tracks.end())
                   return;
               auto track = *it;
               s.tracks.erase(it);
               insertTrack(s.tracks, std::move(track), newIndex);
           });
}

void Edit::mergeTrackInto(const juce::Uuid& fromId, const juce::Uuid& intoId)
{
    if (fromId == intoId)
        return;

    modify("Merge Tracks",
           [&](State& s)
           {
               const auto byId = [&](const juce::Uuid& id)
               { return std::find_if(s.tracks.begin(), s.tracks.end(), [&](const Track& t) { return t.id == id; }); };
               auto from = byId(fromId);
               auto into = byId(intoId);
               if (from == s.tracks.end() || into == s.tracks.end())
                   return;

               const ClipTiming timing(s.grid);
               for (auto c : from->clips)
               {
                   removeRange(into->clips, {c.timelineStartBeats, timing.endBeats(c)}, timing);
                   c.colour = into->colour;
                   into->clips.push_back(c);
               }
               sortClips(into->clips);
               if (isAutomaticTrackName(into->name))
                   into->name = from->name;
               s.tracks.erase(from);
           });
}

bool Edit::isAutomaticTrackName(const juce::String& name)
{
    const juce::String prefix("Track ");
    return name.startsWith(prefix) && name.length() > prefix.length() &&
           name.substring(prefix.length()).containsOnly("0123456789");
}

namespace
{
template <typename Fn>
void forTrack(std::vector<Track>& tracks, const juce::Uuid& id, Fn&& fn)
{
    for (auto& t : tracks)
        if (t.id == id)
            fn(t);
}
} // namespace

void Edit::setTrackName(const juce::Uuid& id, const juce::String& name)
{
    modify("Rename Track", [&](State& s) { forTrack(s.tracks, id, [&](Track& t) { t.name = name; }); });
}

void Edit::setTrackColour(const juce::Uuid& id, juce::Colour colour)
{
    modify("Track Colour", [&](State& s) { forTrack(s.tracks, id, [&](Track& t) { t.colour = colour; }); });
}

void Edit::setTrackVolume(const juce::Uuid& id, float volumeDb)
{
    const auto v = juce::jlimit(TrackMix::minVolumeDb, TrackMix::maxVolumeDb, volumeDb);
    modify("Track Volume", [&](State& s) { forTrack(s.tracks, id, [&](Track& t) { t.mix.volumeDb = v; }); });
}

void Edit::setTrackPan(const juce::Uuid& id, float pan)
{
    const auto p = juce::jlimit(-1.0f, 1.0f, pan);
    modify("Track Pan", [&](State& s) { forTrack(s.tracks, id, [&](Track& t) { t.mix.pan = p; }); });
}

void Edit::setMasterVolume(float volumeDb)
{
    const auto v = juce::jlimit(TrackMix::minVolumeDb, TrackMix::maxVolumeDb, volumeDb);
    modify("Master Volume", [&](State& s) { s.master.volumeDb = v; });
}

void Edit::setMasterChainBypassed(bool bypassed)
{
    modify(bypassed ? "Master A/B: Original" : "Master A/B: Mastered",
           [&](State& s) { s.master.chainBypassed = bypassed; });
}

// --- devices ----------------------------------------------------------------------------------
EffectChainState* Edit::chainIn(State& s, const ChainTarget& target)
{
    if (target.isMaster())
        return &s.master.devices;
    for (auto& t : s.tracks)
        if (t.id == target.trackId)
            return &t.devices;
    return nullptr;
}

const EffectChainState* Edit::getChain(const ChainTarget& target) const noexcept
{
    if (target.isMaster())
        return &state.master.devices;
    if (const auto* t = findTrack(target.trackId))
        return &t->devices;
    return nullptr;
}

juce::Uuid Edit::addDevice(const ChainTarget& target, const juce::String& typeId, const juce::ValueTree& deviceState,
                           std::optional<int> index)
{
    if (getChain(target) == nullptr || typeId.isEmpty())
        return juce::Uuid::null();

    EffectSlot slot;
    slot.typeId = typeId;
    slot.state = deviceState.createCopy();
    const auto id = slot.id;
    modify("Add Device",
           [&](State& s)
           {
               auto* chain = chainIn(s, target);
               const auto size = static_cast<int>(chain->slots.size());
               const auto at = juce::jlimit(0, size, index.value_or(size));
               chain->slots.insert(chain->slots.begin() + at, slot);
           });
    return id;
}

void Edit::removeDevice(const ChainTarget& target, const juce::Uuid& slotId)
{
    modify("Delete Device",
           [&](State& s)
           {
               if (auto* chain = chainIn(s, target))
                   std::erase_if(chain->slots, [&](const EffectSlot& slot) { return slot.id == slotId; });
           });
}

void Edit::moveDevice(const ChainTarget& target, const juce::Uuid& slotId, int newIndex)
{
    modify("Move Device",
           [&](State& s)
           {
               auto* chain = chainIn(s, target);
               if (chain == nullptr)
                   return;
               const auto from = chain->indexOf(slotId);
               if (!from)
                   return;
               auto slot = chain->slots[static_cast<size_t>(*from)];
               chain->slots.erase(chain->slots.begin() + *from);
               const auto at = juce::jlimit(0, static_cast<int>(chain->slots.size()), newIndex);
               chain->slots.insert(chain->slots.begin() + at, std::move(slot));
           });
}

void Edit::setDeviceEnabled(const ChainTarget& target, const juce::Uuid& slotId, bool enabled)
{
    modify(enabled ? "Device On" : "Device Off",
           [&](State& s)
           {
               if (auto* chain = chainIn(s, target))
                   for (auto& slot : chain->slots)
                       if (slot.id == slotId)
                           slot.enabled = enabled;
           });
}

void Edit::setDeviceState(const ChainTarget& target, const juce::Uuid& slotId, const juce::ValueTree& deviceState)
{
    // One copy, shared by every snapshot that holds it; nothing changes it afterwards.
    const auto copy = deviceState.createCopy();
    modify("Change Device",
           [&](State& s)
           {
               if (auto* chain = chainIn(s, target))
                   for (auto& slot : chain->slots)
                       if (slot.id == slotId)
                           slot.state = copy;
           });
}

void Edit::setChain(const ChainTarget& target, const EffectChainState& chain, const juce::String& actionName)
{
    auto copy = chain;
    for (auto& slot : copy.slots)
    {
        if (slot.id.isNull())
            slot.id = juce::Uuid();
        slot.state = slot.state.createCopy();
    }
    modify(actionName,
           [&](State& s)
           {
               if (auto* existing = chainIn(s, target))
                   *existing = copy;
           });
}

void Edit::setTrackMuted(const juce::Uuid& id, bool muted)
{
    modify(muted ? "Mute Track" : "Unmute Track",
           [&](State& s) { forTrack(s.tracks, id, [&](Track& t) { t.mix.muted = muted; }); });
}

void Edit::setTrackSoloed(const juce::Uuid& id, bool soloed, bool exclusive)
{
    modify(soloed ? "Solo Track" : "Unsolo Track",
           [&](State& s)
           {
               for (auto& t : s.tracks)
               {
                   if (t.id == id)
                       t.mix.soloed = soloed;
                   else if (exclusive)
                       t.mix.soloed = false;
               }
           });
}

bool Edit::isAudible(const Track& track, const std::vector<Track>& allTracks) noexcept
{
    if (track.mix.muted)
        return false;
    const bool anySolo = std::any_of(allTracks.begin(), allTracks.end(), [](const Track& t) { return t.mix.soloed; });
    return !anySolo || track.mix.soloed;
}

// --- grid -----------------------------------------------------------------------------------
bool Edit::isSingleUntouched(const State& s)
{
    return s.tracks.size() == 1 && !s.sources.empty() &&
           isUntouched(s.tracks.front(), s.sources.front(), fileBeatsOf(s.sources.front(), true, s.grid));
}

void Edit::applyProjectGrid(State& s, const BeatGrid& grid, bool relayoutSingle)
{
    const auto ratio = s.grid.secondsPerBeat() / grid.secondsPerBeat();
    s.grid = grid;

    if (relayoutSingle)
    {
        const auto& primary = s.sources.front();
        relayout(s.tracks.front(), primary, fileBeatsOf(primary, true, grid), grid);
        return;
    }

    // Unwarped clips play at source speed: they keep their positions in seconds, so nothing overlaps or
    // opens gaps between them. Warped clips follow the tempo: they keep their positions and lengths in
    // beats, so they stay in sync with the grid and each other.
    bool anyUnwarped = false, anyWarped = false;
    for (auto& t : s.tracks)
        for (auto& c : t.clips)
        {
            if (ClipTiming::isWarped(c))
            {
                anyWarped = true;
                continue;
            }
            c.timelineStartBeats *= ratio;
            anyUnwarped = true;
        }

    // Where the two kinds share a track they may now run into each other.
    const ClipTiming timing(grid);
    for (auto& t : s.tracks)
    {
        sortClips(t.clips);
        trimOverlaps(t.clips, timing);
    }

    // The loop is a stretch of music: it stays in beats once every clip follows the tempo, and keeps its
    // place in seconds otherwise (as it always did).
    if (anyUnwarped || !anyWarped)
    {
        s.loop.range.start *= ratio;
        s.loop.range.end *= ratio;
    }
}

void Edit::setBeatGrid(const BeatGrid& grid)
{
    // Only the project grid changes: every source keeps its own tempo and bar 1.
    modify("Change Grid", [&](State& s) { applyProjectGrid(s, grid, isSingleUntouched(s)); });
}

void Edit::setBpm(double bpm)
{
    auto g = state.grid;
    g.setBpm(bpm);
    setBeatGrid(g);
}

void Edit::setFirstBeatSeconds(double seconds)
{
    auto g = state.grid;
    g.setFirstBeatSeconds(seconds);
    setBeatGrid(g);
}

// --- queries --------------------------------------------------------------------------------
const Clip* Edit::findClip(const juce::Uuid& id) const
{
    for (const auto& t : state.tracks)
        for (const auto& c : t.clips)
            if (c.id == id)
                return &c;
    return nullptr;
}

Clip* Edit::findClipIn(State& s, const juce::Uuid& id, int* trackIndex)
{
    for (size_t ti = 0; ti < s.tracks.size(); ++ti)
        for (auto& c : s.tracks[ti].clips)
            if (c.id == id)
            {
                if (trackIndex != nullptr)
                    *trackIndex = static_cast<int>(ti);
                return &c;
            }
    return nullptr;
}

const Clip* Edit::clipAt(int trackIndex, double beat) const
{
    if (!juce::isPositiveAndBelow(trackIndex, static_cast<int>(state.tracks.size())))
        return nullptr;
    for (const auto& c : state.tracks[static_cast<size_t>(trackIndex)].clips)
        if (beat >= c.timelineStartBeats - eps && beat < getClipEndBeats(c) - eps)
            return &c;
    return nullptr;
}

double Edit::getLengthBeats() const noexcept
{
    double end = 0.0;
    for (const auto& t : state.tracks)
        for (const auto& c : t.clips)
            end = juce::jmax(end, getClipEndBeats(c));
    return end;
}

// --- clip list helpers ----------------------------------------------------------------------
void Edit::sortClips(std::vector<Clip>& clips)
{
    std::stable_sort(clips.begin(), clips.end(),
                     [](const Clip& a, const Clip& b) { return a.timelineStartBeats < b.timelineStartBeats; });
}

std::optional<size_t> Edit::splitClipsAt(std::vector<Clip>& clips, double beat, const ClipTiming& timing)
{
    for (size_t i = 0; i < clips.size(); ++i)
    {
        auto& c = clips[i];
        if (beat > c.timelineStartBeats + eps && beat < timing.endBeats(c) - eps)
        {
            auto right = c;
            right.id = juce::Uuid();
            right.sourceStartSeconds = timing.beatToSourceSeconds(c, beat);
            right.timelineStartBeats = beat;
            c.sourceEndSeconds = right.sourceStartSeconds;
            // The cut is a new edge inside continuous audio: no fades there (the clip's own fade-in
            // stays on the left part and its fade-out on the right part).
            c.fadeOut = {};
            right.fadeIn = {};
            clips.insert(clips.begin() + static_cast<std::ptrdiff_t>(i) + 1, right);
            return i + 1;
        }
    }
    return std::nullopt;
}

void Edit::removeRange(std::vector<Clip>& clips, BeatRange r, const ClipTiming& timing)
{
    if (r.isEmpty())
        return;

    splitClipsAt(clips, r.start, timing);
    splitClipsAt(clips, r.end, timing);
    std::erase_if(clips, [&](const Clip& c)
                  { return c.timelineStartBeats >= r.start - eps && timing.endBeats(c) <= r.end + eps; });
}

void Edit::shiftFrom(std::vector<Clip>& clips, double fromBeat, double delta)
{
    for (auto& c : clips)
        if (c.timelineStartBeats >= fromBeat - eps)
            c.timelineStartBeats += delta;
}

std::vector<Clip> Edit::copyRange(const std::vector<Clip>& clips, BeatRange r, const ClipTiming& timing)
{
    auto copy = clips;
    splitClipsAt(copy, r.start, timing);
    splitClipsAt(copy, r.end, timing);

    std::vector<Clip> result;
    for (auto c : copy)
    {
        if (c.timelineStartBeats >= r.start - eps && timing.endBeats(c) <= r.end + eps)
        {
            c.id = juce::Uuid();
            result.push_back(c);
        }
    }
    return result;
}

// --- clipboard ------------------------------------------------------------------------------
ClipboardContent Edit::copyTime(BeatRange range) const
{
    ClipboardContent content;
    if (range.isEmpty() || state.tracks.empty())
        return content;

    for (size_t ti = 0; ti < state.tracks.size(); ++ti)
        for (auto& c : copyRange(state.tracks[ti].clips, range, getClipTiming()))
        {
            c.timelineStartBeats -= range.start;
            content.clips.push_back({static_cast<int>(ti), c});
        }

    content.lengthBeats = range.length();
    content.firstTrackIndex = 0;
    content.trackSpan = static_cast<int>(state.tracks.size());
    return content;
}

ClipboardContent Edit::copySelectedClips(const juce::Array<juce::Uuid>& ids) const
{
    ClipboardContent content;
    const auto timing = getClipTiming();
    double start = std::numeric_limits<double>::max(), end = 0.0;
    int firstTrack = std::numeric_limits<int>::max(), lastTrack = 0;

    for (size_t ti = 0; ti < state.tracks.size(); ++ti)
        for (const auto& c : state.tracks[ti].clips)
        {
            if (!ids.contains(c.id))
                continue;
            content.clips.push_back({static_cast<int>(ti), c});
            start = juce::jmin(start, c.timelineStartBeats);
            end = juce::jmax(end, timing.endBeats(c));
            firstTrack = juce::jmin(firstTrack, static_cast<int>(ti));
            lastTrack = juce::jmax(lastTrack, static_cast<int>(ti));
        }
    if (content.clips.empty())
        return {};

    for (auto& item : content.clips)
    {
        item.clip.timelineStartBeats -= start;
        item.trackOffset -= firstTrack;
    }
    content.lengthBeats = end - start;
    content.firstTrackIndex = firstTrack;
    content.trackSpan = lastTrack - firstTrack + 1;
    return content;
}

juce::Array<juce::Uuid> Edit::paste(const ClipboardContent& content, double atBeats, std::optional<int> trackIndex)
{
    juce::Array<juce::Uuid> pasted;
    if (content.isEmpty())
        return pasted;

    const auto at = juce::jmax(0.0, atBeats);
    const auto base = juce::jmax(0, trackIndex.value_or(content.firstTrackIndex));
    modify("Paste",
           [&](State& s)
           {
               const auto numTracks = static_cast<int>(s.tracks.size());
               const ClipTiming timing(s.grid);
               for (int k = 0; k < content.trackSpan; ++k)
                   if (base + k < numTracks)
                       removeRange(s.tracks[static_cast<size_t>(base + k)].clips, {at, at + content.lengthBeats},
                                   timing);

               for (const auto& item : content.clips)
               {
                   const auto target = base + item.trackOffset;
                   if (target >= numTracks)
                       continue;
                   auto c = item.clip;
                   c.id = juce::Uuid();
                   c.timelineStartBeats += at;
                   s.tracks[static_cast<size_t>(target)].clips.push_back(c);
                   pasted.add(c.id);
               }
           });
    return pasted;
}

// --- editing --------------------------------------------------------------------------------
juce::Array<juce::Uuid> Edit::splitAt(double beat)
{
    juce::Array<juce::Uuid> all;
    for (const auto& t : state.tracks)
        all.add(t.id);
    return splitAt(beat, all);
}

juce::Array<juce::Uuid> Edit::splitAt(double beat, const juce::Array<juce::Uuid>& trackIds)
{
    juce::Array<juce::Uuid> newIds;
    modify("Split",
           [&](State& s)
           {
               for (auto& t : s.tracks)
                   if (trackIds.contains(t.id))
                       if (auto i = splitClipsAt(t.clips, beat, ClipTiming(s.grid)))
                           newIds.add(t.clips[*i].id);
           });
    return newIds;
}

void Edit::splitRange(BeatRange range)
{
    juce::Array<juce::Uuid> all;
    for (const auto& t : state.tracks)
        all.add(t.id);
    splitRange(range, all);
}

void Edit::splitRange(BeatRange range, const juce::Array<juce::Uuid>& trackIds)
{
    modify("Split",
           [&](State& s)
           {
               for (auto& t : s.tracks)
               {
                   if (!trackIds.contains(t.id))
                       continue;
                   splitClipsAt(t.clips, range.start, ClipTiming(s.grid));
                   splitClipsAt(t.clips, range.end, ClipTiming(s.grid));
               }
           });
}

void Edit::deleteClips(const juce::Array<juce::Uuid>& ids)
{
    modify("Delete",
           [&](State& s)
           {
               for (auto& t : s.tracks)
                   std::erase_if(t.clips, [&](const Clip& c) { return ids.contains(c.id); });
           });
}

void Edit::clearRange(BeatRange range)
{
    modify("Delete",
           [&](State& s)
           {
               for (auto& t : s.tracks)
                   removeRange(t.clips, range, ClipTiming(s.grid));
           });
}

void Edit::deleteTime(BeatRange range)
{
    if (range.isEmpty())
        return;

    modify("Delete Time",
           [&](State& s)
           {
               for (auto& t : s.tracks)
               {
                   removeRange(t.clips, range, ClipTiming(s.grid));
                   shiftFrom(t.clips, range.end, -range.length());
               }
           });
}

void Edit::duplicateTime(BeatRange range)
{
    if (range.isEmpty())
        return;

    modify("Duplicate Time",
           [&](State& s)
           {
               const ClipTiming timing(s.grid);
               for (auto& t : s.tracks)
               {
                   auto pieces = copyRange(t.clips, range, timing);
                   splitClipsAt(t.clips, range.end, timing);
                   shiftFrom(t.clips, range.end, range.length());

                   for (auto& p : pieces)
                   {
                       p.timelineStartBeats += range.length();
                       t.clips.push_back(p);
                   }
               }
           });
}

juce::Array<juce::Uuid> Edit::duplicateRange(BeatRange range, const juce::Array<juce::Uuid>& trackIds)
{
    juce::Array<juce::Uuid> copies;
    if (range.isEmpty())
        return copies;

    modify("Duplicate",
           [&](State& s)
           {
               const ClipTiming timing(s.grid);
               const BeatRange target{range.end, range.end + range.length()};
               for (auto& t : s.tracks)
               {
                   if (!trackIds.contains(t.id))
                       continue;

                   auto pieces = copyRange(t.clips, range, timing);
                   removeRange(t.clips, target, timing);
                   for (auto& p : pieces)
                   {
                       p.timelineStartBeats += range.length();
                       t.clips.push_back(p);
                       copies.add(p.id);
                   }
               }
           });
    return copies;
}

void Edit::insertSilence(BeatRange range)
{
    if (range.isEmpty())
        return;

    modify("Insert Silence",
           [&](State& s)
           {
               for (auto& t : s.tracks)
               {
                   splitClipsAt(t.clips, range.start, ClipTiming(s.grid));
                   shiftFrom(t.clips, range.start, range.length());
               }
           });
}

void Edit::moveClip(const juce::Uuid& id, double newStartBeats)
{
    juce::Array<juce::Uuid> ids;
    ids.add(id);
    if (const auto* c = findClip(id))
        moveClips(ids, newStartBeats - c->timelineStartBeats);
}

namespace
{
/** For PlaceMode::crossfade: how far (in beats) `placed` overlaps the end of a clip that starts before
    it and ends inside it ({.start}), and the start of a clip that starts inside it and ends after it
    ({.end}). A clip it lands in the middle of, or covers entirely, gives no crossfade. */
BeatRange crossfadeOverlaps(const std::vector<Clip>& clips, BeatRange placed, const ClipTiming& timing)
{
    double head = 0.0, tail = 0.0;
    for (const auto& c : clips)
    {
        const BeatRange other{c.timelineStartBeats, timing.endBeats(c)};
        if (other.start < placed.start - eps && other.end > placed.start + eps && other.end <= placed.end + eps)
            head = juce::jmax(head, other.end - placed.start);
        if (other.start > placed.start + eps && other.start < placed.end - eps && other.end >= placed.end - eps)
            tail = juce::jmax(tail, placed.end - other.start);
    }
    return {head, tail};
}

/** Lengthen a fade to at least `seconds` for a crossfade. A clip that had no fade there gets an
    equal-power one, which keeps the level steady across unrelated material. */
void extendFadeForCrossfade(ClipFade& fade, double seconds)
{
    if (seconds <= 0.0)
        return;
    if (!fade.isActive())
        fade.curve = FadeCurve::equalPower;
    fade.seconds = juce::jmax(fade.seconds, seconds);
}
} // namespace

juce::Array<juce::Uuid> Edit::placeClips(State& s, const juce::Array<juce::Uuid>& ids, double deltaBeats,
                                         int trackDelta, bool keepOriginals, PlaceMode mode)
{
    const ClipTiming timing(s.grid);
    std::vector<std::pair<int, Clip>> placed;
    for (size_t ti = 0; ti < s.tracks.size(); ++ti)
        for (const auto& c : s.tracks[ti].clips)
            if (ids.contains(c.id))
                placed.emplace_back(static_cast<int>(ti), c);

    if (placed.empty())
        return {};

    // Don't let anything move before the start of the timeline or off the track list.
    double earliest = std::numeric_limits<double>::max();
    int firstTrack = std::numeric_limits<int>::max(), lastTrack = 0;
    for (const auto& [ti, c] : placed)
    {
        earliest = juce::jmin(earliest, c.timelineStartBeats);
        firstTrack = juce::jmin(firstTrack, ti);
        lastTrack = juce::jmax(lastTrack, ti);
    }
    const auto delta = juce::jmax(deltaBeats, -earliest);
    const auto td = juce::jlimit(-firstTrack, static_cast<int>(s.tracks.size()) - 1 - lastTrack, trackDelta);

    if (!keepOriginals)
        for (auto& t : s.tracks)
            std::erase_if(t.clips, [&](const Clip& c) { return ids.contains(c.id); });

    juce::Array<juce::Uuid> placedIds;
    for (auto& [ti, c] : placed)
    {
        if (keepOriginals)
            c.id = juce::Uuid();
        c.timelineStartBeats += delta;
        ti += td;
        auto& target = s.tracks[static_cast<size_t>(ti)].clips;
        const BeatRange range{c.timelineStartBeats, timing.endBeats(c)};
        if (mode == PlaceMode::crossfade)
        {
            // The overlapped audio is still in the neighbours' sources after the overwrite below,
            // so they can play on under the new fades.
            const auto overlaps = crossfadeOverlaps(target, range, timing);
            extendFadeForCrossfade(c.fadeIn, timing.beatsToSourceSeconds(c, overlaps.start));
            extendFadeForCrossfade(c.fadeOut, timing.beatsToSourceSeconds(c, overlaps.end));
            c.clampFades();
        }
        removeRange(target, range, timing);
        placedIds.add(c.id);
    }

    for (auto& [ti, c] : placed)
        s.tracks[static_cast<size_t>(ti)].clips.push_back(c);
    return placedIds;
}

void Edit::moveClips(const juce::Array<juce::Uuid>& ids, double deltaBeats, int trackDelta, PlaceMode mode)
{
    modify("Move", [&](State& s) { placeClips(s, ids, deltaBeats, trackDelta, false, mode); });
}

juce::Array<juce::Uuid> Edit::copyClips(const juce::Array<juce::Uuid>& ids, double deltaBeats, int trackDelta,
                                        PlaceMode mode)
{
    juce::Array<juce::Uuid> copies;
    modify("Copy", [&](State& s) { copies = placeClips(s, ids, deltaBeats, trackDelta, true, mode); });
    return copies;
}

namespace
{
/** Take a clip out of its track for re-placing; returns its track index, or -1. */
int takeClip(std::vector<Track>& tracks, const juce::Uuid& id, Clip& out)
{
    for (size_t ti = 0; ti < tracks.size(); ++ti)
    {
        auto& clips = tracks[ti].clips;
        auto it = std::find_if(clips.begin(), clips.end(), [&](const Clip& c) { return c.id == id; });
        if (it != clips.end())
        {
            out = *it;
            clips.erase(it);
            return static_cast<int>(ti);
        }
    }
    return -1;
}

double sourceLength(const std::vector<Source>& sources, const Clip& c)
{
    for (const auto& s : sources)
        if (s.id == c.sourceId)
            return s.lengthSeconds;
    return c.sourceEndSeconds;
}
} // namespace

void Edit::trimClipStart(const juce::Uuid& id, double newStartBeats)
{
    modify("Trim Clip",
           [&](State& s)
           {
               const ClipTiming timing(s.grid);
               Clip c;
               const auto ti = takeClip(s.tracks, id, c);
               if (ti < 0)
                   return;

               c = timing.withStartTrimmed(c, newStartBeats);

               auto& clips = s.tracks[static_cast<size_t>(ti)].clips;
               removeRange(clips, {c.timelineStartBeats, timing.endBeats(c)}, timing);
               clips.push_back(c);
           });
}

void Edit::trimClipEnd(const juce::Uuid& id, double newEndBeats)
{
    modify("Trim Clip",
           [&](State& s)
           {
               const ClipTiming timing(s.grid);
               Clip c;
               const auto ti = takeClip(s.tracks, id, c);
               if (ti < 0)
                   return;

               c = timing.withEndTrimmed(c, newEndBeats, sourceLength(s.sources, c));

               auto& clips = s.tracks[static_cast<size_t>(ti)].clips;
               removeRange(clips, {c.timelineStartBeats, timing.endBeats(c)}, timing);
               clips.push_back(c);
           });
}

void Edit::setClipSourceRange(const juce::Uuid& id, double sourceStartSeconds, double sourceEndSeconds)
{
    modify("Change Clip Region",
           [&](State& s)
           {
               const ClipTiming timing(s.grid);
               Clip c;
               const auto ti = takeClip(s.tracks, id, c);
               if (ti < 0)
                   return;

               const auto length = sourceLength(s.sources, c);
               const auto minSeconds = timing.beatsToSourceSeconds(c, minClipBeats);
               c.sourceStartSeconds = juce::jlimit(0.0, juce::jmax(0.0, length - minSeconds), sourceStartSeconds);
               c.sourceEndSeconds =
                   juce::jlimit(c.sourceStartSeconds + minSeconds,
                                juce::jmax(c.sourceStartSeconds + minSeconds, length), sourceEndSeconds);

               auto& clips = s.tracks[static_cast<size_t>(ti)].clips;
               removeRange(clips, {c.timelineStartBeats, timing.endBeats(c)}, timing);
               clips.push_back(c);
           });
}

void Edit::setClipFade(const juce::Uuid& id, FadeEdge edge, double seconds)
{
    modify(edge == FadeEdge::in ? "Fade In" : "Fade Out",
           [&](State& s)
           {
               auto* c = findClipIn(s, id);
               if (c == nullptr)
                   return;
               const auto other = edge == FadeEdge::in ? c->fadeOut.seconds : c->fadeIn.seconds;
               const auto room = juce::jmax(0.0, c->getSourceLengthSeconds() - other);
               c->fade(edge).seconds = juce::jlimit(0.0, room, seconds);
           });
}

void Edit::setClipFadeCurve(const juce::Uuid& id, FadeEdge edge, FadeCurve curve)
{
    modify("Fade Curve",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->fade(edge).curve = curve;
           });
}

void Edit::removeClipFades(const juce::Uuid& id)
{
    modify("Remove Fades",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
               {
                   c->fadeIn.seconds = 0.0;
                   c->fadeOut.seconds = 0.0;
               }
           });
}

void Edit::setClipGain(const juce::Uuid& id, float gainDb)
{
    modify("Clip Gain",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->gainDb = juce::jlimit(-70.0f, 24.0f, gainDb);
           });
}

void Edit::setClipName(const juce::Uuid& id, const juce::String& name)
{
    modify("Rename Clip",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->name = name;
           });
}

void Edit::setClipColour(const juce::Uuid& id, juce::Colour colour)
{
    modify("Clip Colour",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->colour = colour;
           });
}

// --- loop -----------------------------------------------------------------------------------
void Edit::setLoop(const LoopRegion& loop)
{
    auto l = loop;
    l.range.start = juce::jmax(0.0, l.range.start);
    if (l.range.end < l.range.start + minClipBeats)
        l.range.end = l.range.start + minClipBeats;

    modify("Change Loop", [&](State& s) { s.loop = l; });
}

void Edit::setLoopEnabled(bool enabled)
{
    auto l = state.loop;
    l.enabled = enabled;
    setLoop(l);
}

// --- single-track view ----------------------------------------------------------------------
juce::File Edit::getSourceFile() const
{
    const auto* primary = getPrimarySource();
    return primary != nullptr ? primary->file : juce::File();
}

double Edit::getSourceLengthSeconds() const noexcept
{
    const auto* primary = getPrimarySource();
    return primary != nullptr ? primary->lengthSeconds : 0.0;
}

const std::vector<Clip>& Edit::getClips() const noexcept
{
    static const std::vector<Clip> none;
    return state.tracks.empty() ? none : state.tracks.front().clips;
}

// --- warp and pitch ---------------------------------------------------------------------------
void Edit::setClipWarp(const juce::Uuid& id, bool warp)
{
    modify(warp ? "Warp Clip" : "Unwarp Clip",
           [&](State& s)
           {
               int trackIndex = -1;
               auto* c = findClipIn(s, id, &trackIndex);
               if (c == nullptr || c->warp == warp)
                   return;
               c->warp = warp;
               // The clip keeps its start; a longer clip is cut back at the next clip rather than
               // overwriting it.
               auto& clips = s.tracks[static_cast<size_t>(trackIndex)].clips;
               sortClips(clips);
               trimOverlaps(clips, ClipTiming(s.grid));
           });
}

void Edit::setClipWarpMarkers(const juce::Uuid& id, std::vector<WarpMarker> markers)
{
    // Sorted, and only anchors that move forward in both source time and beats.
    const auto valid = WarpMarkers::sanitised(std::move(markers));
    changeWarpMarkers(id, "Warp Markers", [&](Clip& c, const ClipTiming&) { c.warpMarkers = valid; });
}

void Edit::changeWarpMarkers(const juce::Uuid& id, const juce::String& actionName,
                             const std::function<void(Clip&, const ClipTiming&)>& change)
{
    modify(actionName,
           [&](State& s)
           {
               int trackIndex = -1;
               auto* c = findClipIn(s, id, &trackIndex);
               if (c == nullptr)
                   return;
               const ClipTiming timing(s.grid);
               change(*c, timing);
               if (!WarpMarkers::isValid(c->warpMarkers)) // e.g. markers from an older project
                   c->warpMarkers = WarpMarkers::sanitised(c->warpMarkers);
               auto& clips = s.tracks[static_cast<size_t>(trackIndex)].clips;
               sortClips(clips);
               trimOverlaps(clips, timing);
           });
}

// --- warp markers -----------------------------------------------------------------------------
std::optional<int> Edit::addWarpMarker(const juce::Uuid& id, double sourceSeconds)
{
    const auto* clip = findClip(id);
    if (clip == nullptr || !ClipTiming::isWarped(*clip) || !std::isfinite(sourceSeconds) || sourceSeconds < 0.0)
        return std::nullopt;

    std::optional<int> added;
    changeWarpMarkers(id, "Add Warp Marker",
                      [&](Clip& c, const ClipTiming& timing)
                      {
                          auto markers = c.warpMarkers;
                          const auto marker = WarpMarkers::markerAt(c, timing, sourceSeconds);
                          WarpMarkers::addEdgeAnchors(c, timing, markers);
                          if (const auto index = WarpMarkers::insert(markers, marker))
                          {
                              c.warpMarkers = std::move(markers);
                              added = static_cast<int>(*index);
                          }
                      });
    return added;
}

void Edit::moveWarpMarkerToBeat(const juce::Uuid& id, int index, double timelineBeat)
{
    if (index < 0 || !std::isfinite(timelineBeat))
        return;
    const auto i = static_cast<size_t>(index);
    changeWarpMarkers(id, "Move Warp Marker",
                      [&](Clip& c, const ClipTiming& timing)
                      {
                          if (i >= c.warpMarkers.size())
                              return;
                          if (const auto beat = WarpMarkers::beatForTimelinePosition(c, timing, i, timelineBeat))
                              c.warpMarkers[i].beat = *beat;
                      });
}

void Edit::moveWarpMarkerSource(const juce::Uuid& id, int index, double sourceSeconds)
{
    if (index < 0 || !std::isfinite(sourceSeconds))
        return;
    const auto i = static_cast<size_t>(index);
    changeWarpMarkers(id, "Move Warp Marker",
                      [&](Clip& c, const ClipTiming&)
                      {
                          if (i < c.warpMarkers.size())
                              c.warpMarkers[i].sourceSeconds =
                                  WarpMarkers::sourceLimits(c.warpMarkers, i).clamp(sourceSeconds);
                      });
}

void Edit::removeWarpMarker(const juce::Uuid& id, int index)
{
    if (index < 0)
        return;
    const auto i = static_cast<size_t>(index);
    changeWarpMarkers(id, "Delete Warp Marker",
                      [&](Clip& c, const ClipTiming&)
                      {
                          if (i < c.warpMarkers.size())
                              c.warpMarkers.erase(c.warpMarkers.begin() + static_cast<std::ptrdiff_t>(i));
                      });
}

void Edit::clearWarpMarkers(const juce::Uuid& id)
{
    changeWarpMarkers(id, "Clear Warp Markers", [](Clip& c, const ClipTiming&) { c.warpMarkers.clear(); });
}

int Edit::autoWarpClip(const juce::Uuid& id, const std::vector<double>& beatTimes, int beatsPerMarker)
{
    const auto* clip = findClip(id);
    const auto* source = clip != nullptr ? findSourceOfClip(*clip) : nullptr;
    if (source == nullptr || source->bpm <= 0.0)
        return 0;

    int placed = 0;
    changeWarpMarkers(id, "Auto-Warp",
                      [&](Clip& c, const ClipTiming& timing)
                      {
                          c.warp = true;
                          c.sourceBpm = source->bpm;

                          // The beat nearest bar 1 keeps (to the nearest whole beat) the beat it has now, so
                          // the clip barely moves.
                          WarpMarkers::AutoWarpOptions options;
                          options.beatsPerMarker = beatsPerMarker;
                          options.downbeatSeconds = source->firstBeatSeconds;
                          options.secondsPerBeat = 60.0 / source->bpm;
                          const auto probe = WarpMarkers::markersFromBeats(beatTimes, options, 0.0);
                          if (probe.size() < 2)
                              return;
                          const auto reference = std::find_if(probe.begin(), probe.end(), [](const WarpMarker& m)
                                                              { return std::abs(m.beat) < 0.5; });
                          const auto referenceSeconds =
                              reference != probe.end() ? reference->sourceSeconds : probe.front().sourceSeconds;
                          const auto base = std::round(timing.sourceSecondsToWarpBeat(c, referenceSeconds));

                          auto markers = probe;
                          for (auto& m : markers)
                              m.beat += base;
                          WarpMarkers::addEdgeAnchors(c, timing, markers);
                          c.warpMarkers = WarpMarkers::sanitised(std::move(markers));

                          // Every marker is a whole number of beats from the reference: put it on a timeline
                          // beat and they all land on the grid.
                          const auto at = timing.sourceSecondsToBeat(c, referenceSeconds);
                          auto shift = std::round(at) - at;
                          if (c.timelineStartBeats + shift < 0.0)
                              shift += 1.0;
                          c.timelineStartBeats = juce::jmax(0.0, c.timelineStartBeats + shift);
                          placed = static_cast<int>(c.warpMarkers.size());
                      });
    return placed;
}

void Edit::setClipTranspose(const juce::Uuid& id, int semitones)
{
    const auto value = juce::jlimit(-Clip::maxTransposeSemitones, Clip::maxTransposeSemitones, semitones);
    modify("Transpose Clip",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->transposeSemitones = value;
           });
}

void Edit::setClipCents(const juce::Uuid& id, int cents)
{
    const auto value = juce::jlimit(-Clip::maxCents, Clip::maxCents, cents);
    modify("Detune Clip",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->cents = value;
           });
}

void Edit::setClipPreserveFormants(const juce::Uuid& id, bool preserve)
{
    modify(preserve ? "Preserve Formants" : "Shift Formants",
           [&](State& s)
           {
               if (auto* c = findClipIn(s, id))
                   c->preserveFormants = preserve;
           });
}

} // namespace gedit::model
