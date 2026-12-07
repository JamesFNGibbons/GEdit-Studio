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

#include "Edit.h"

#include <algorithm>
#include <cmath>

namespace gedit::model
{

namespace
{
constexpr double eps = Edit::epsilon;
constexpr double minClipBeats = 1.0 / 64.0;

double clipEnd(const Clip& c, double spb) { return c.timelineStartBeats + c.getSourceLengthSeconds() / spb; }

Clip makeInitialClip(const juce::File& file, double lengthSeconds, const BeatGrid& grid)
{
    // Start the clip on the earliest beat line in the file, and place it so the grid's
    // first downbeat falls on a bar line of the timeline.
    // A downbeat slightly before the file starts (tempo detection can put it a few ms early) keeps
    // the audio from 0 and places it just after bar 1, rather than skipping the first beat.
    const auto spb = grid.secondsPerBeat();
    const auto firstBeat = grid.getFirstBeatSeconds();
    const auto beatsBeforeDownbeat = firstBeat < 0.0 ? 0.0 : std::floor(firstBeat / spb + eps);
    const auto beatLine = firstBeat - beatsBeforeDownbeat * spb;
    const auto sourceStart = juce::jmax(0.0, beatLine);
    const auto bpb = grid.getBeatsPerBar();
    const auto offset =
        std::fmod(static_cast<double>(bpb) - std::fmod(beatsBeforeDownbeat, bpb), bpb) + (sourceStart - beatLine) / spb;

    Clip c;
    c.name = file.getFileNameWithoutExtension();
    c.colour = clipColourForIndex(0);
    c.sourceStartSeconds = sourceStart;
    c.sourceEndSeconds = lengthSeconds;
    c.timelineStartBeats = offset;
    return c;
}

bool isUntouchedSingleClip(const std::vector<Clip>& clips, double lengthSeconds, const BeatGrid& grid)
{
    if (clips.size() != 1)
        return false;
    const auto& c = clips.front();
    return std::abs(c.sourceEndSeconds - lengthSeconds) < 1.0e-6 && c.sourceStartSeconds < grid.secondsPerBeat() + eps;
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

    int getSizeInUnits() override { return static_cast<int>(before.clips.size() + after.clips.size()) + 1; }

    juce::UndoableAction* createCoalescedAction(juce::UndoableAction* next) override
    {
        if (auto* n = dynamic_cast<SnapshotAction*>(next); n != nullptr && &n->edit == &edit)
            return new SnapshotAction(edit, before, n->after);
        return nullptr;
    }

private:
    Edit& edit;
    State before, after;
};

// =============================================================================================
void Edit::modify(const juce::String& actionName, const std::function<void(State&)>& change)
{
    State next = state;
    change(next);
    sortClips(next.clips);

    if (next.clips == state.clips && next.loop == state.loop && next.grid == state.grid)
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

// --- source ---------------------------------------------------------------------------------
void Edit::setSource(const juce::File& file, double lengthSeconds)
{
    sourceFile = file;
    sourceLengthSeconds = juce::jmax(0.0, lengthSeconds);

    state = {};
    if (hasSource())
        state.clips.push_back(makeInitialClip(sourceFile, sourceLengthSeconds, state.grid));

    undoManager.clearUndoHistory();
    notify();
}

Edit::ProjectState Edit::getProjectState() const
{
    return {sourceFile, sourceLengthSeconds, state.grid, state.clips, state.loop};
}

void Edit::loadProjectState(const ProjectState& project)
{
    sourceFile = project.sourceFile;
    sourceLengthSeconds = juce::jmax(0.0, project.sourceLengthSeconds);

    state = {};
    state.grid = project.grid;
    state.clips = project.clips;
    state.loop = project.loop;
    sortClips(state.clips);

    undoManager.clearUndoHistory();
    notify();
}

void Edit::resetToSingleClip()
{
    modify("Reset Arrangement",
           [this](State& s)
           {
               s.clips.clear();
               if (hasSource())
                   s.clips.push_back(makeInitialClip(sourceFile, sourceLengthSeconds, s.grid));
           });
}

// --- grid -----------------------------------------------------------------------------------
void Edit::setBeatGrid(const BeatGrid& grid)
{
    modify("Change Grid",
           [this, grid](State& s)
           {
               const bool relayout = isUntouchedSingleClip(s.clips, sourceLengthSeconds, s.grid);
               const auto ratio = s.grid.secondsPerBeat() / grid.secondsPerBeat();
               s.grid = grid;

               if (relayout)
               {
                   auto clip = makeInitialClip(sourceFile, sourceLengthSeconds, grid);
                   clip.id = s.clips.front().id;
                   clip.name = s.clips.front().name;
                   clip.colour = s.clips.front().colour;
                   clip.gainDb = s.clips.front().gainDb;
                   s.clips.front() = clip;
                   return;
               }

               // Keep clips at the same positions in seconds so nothing overlaps or opens gaps.
               for (auto& c : s.clips)
                   c.timelineStartBeats *= ratio;
               s.loop.range.start *= ratio;
               s.loop.range.end *= ratio;
           });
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
    for (const auto& c : state.clips)
        if (c.id == id)
            return &c;
    return nullptr;
}

std::optional<size_t> Edit::indexOf(const juce::Uuid& id) const
{
    for (size_t i = 0; i < state.clips.size(); ++i)
        if (state.clips[i].id == id)
            return i;
    return std::nullopt;
}

const Clip* Edit::clipAt(double beat) const
{
    for (const auto& c : state.clips)
        if (beat >= c.timelineStartBeats - eps && beat < getClipEndBeats(c) - eps)
            return &c;
    return nullptr;
}

double Edit::getLengthBeats() const noexcept
{
    double end = 0.0;
    for (const auto& c : state.clips)
        end = juce::jmax(end, getClipEndBeats(c));
    return end;
}

// --- clip list helpers ----------------------------------------------------------------------
void Edit::sortClips(std::vector<Clip>& clips)
{
    std::stable_sort(clips.begin(), clips.end(),
                     [](const Clip& a, const Clip& b) { return a.timelineStartBeats < b.timelineStartBeats; });
}

std::optional<size_t> Edit::splitClipsAt(std::vector<Clip>& clips, double beat, double spb)
{
    for (size_t i = 0; i < clips.size(); ++i)
    {
        auto& c = clips[i];
        if (beat > c.timelineStartBeats + eps && beat < clipEnd(c, spb) - eps)
        {
            auto right = c;
            right.id = juce::Uuid();
            right.sourceStartSeconds = c.sourceStartSeconds + (beat - c.timelineStartBeats) * spb;
            right.timelineStartBeats = beat;
            c.sourceEndSeconds = right.sourceStartSeconds;
            clips.insert(clips.begin() + static_cast<std::ptrdiff_t>(i) + 1, right);
            return i + 1;
        }
    }
    return std::nullopt;
}

void Edit::removeRange(std::vector<Clip>& clips, BeatRange r, double spb)
{
    if (r.isEmpty())
        return;

    splitClipsAt(clips, r.start, spb);
    splitClipsAt(clips, r.end, spb);
    std::erase_if(clips, [&](const Clip& c)
                  { return c.timelineStartBeats >= r.start - eps && clipEnd(c, spb) <= r.end + eps; });
}

void Edit::shiftFrom(std::vector<Clip>& clips, double fromBeat, double delta)
{
    for (auto& c : clips)
        if (c.timelineStartBeats >= fromBeat - eps)
            c.timelineStartBeats += delta;
}

std::vector<Clip> Edit::copyRange(const std::vector<Clip>& clips, BeatRange r, double spb)
{
    auto copy = clips;
    splitClipsAt(copy, r.start, spb);
    splitClipsAt(copy, r.end, spb);

    std::vector<Clip> result;
    for (auto c : copy)
    {
        if (c.timelineStartBeats >= r.start - eps && clipEnd(c, spb) <= r.end + eps)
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
    if (range.isEmpty())
        return content;

    content.clips = copyRange(state.clips, range, secondsPerBeat());
    for (auto& c : content.clips)
        c.timelineStartBeats -= range.start;
    content.lengthBeats = range.length();
    return content;
}

ClipboardContent Edit::copySelectedClips(const juce::Array<juce::Uuid>& ids) const
{
    ClipboardContent content;
    const auto spb = secondsPerBeat();
    double start = std::numeric_limits<double>::max(), end = 0.0;
    for (const auto& c : state.clips)
    {
        if (!ids.contains(c.id))
            continue;
        content.clips.push_back(c);
        start = juce::jmin(start, c.timelineStartBeats);
        end = juce::jmax(end, clipEnd(c, spb));
    }
    if (content.clips.empty())
        return {};

    for (auto& c : content.clips)
        c.timelineStartBeats -= start;
    content.lengthBeats = end - start;
    return content;
}

juce::Array<juce::Uuid> Edit::paste(const ClipboardContent& content, double atBeats)
{
    juce::Array<juce::Uuid> pasted;
    if (content.isEmpty())
        return pasted;

    const auto at = juce::jmax(0.0, atBeats);
    modify("Paste",
           [&](State& s)
           {
               removeRange(s.clips, {at, at + content.lengthBeats}, s.grid.secondsPerBeat());
               for (auto c : content.clips)
               {
                   c.id = juce::Uuid();
                   c.timelineStartBeats += at;
                   s.clips.push_back(c);
                   pasted.add(c.id);
               }
           });
    return pasted;
}

// --- editing --------------------------------------------------------------------------------
std::optional<juce::Uuid> Edit::splitAt(double beat)
{
    std::optional<juce::Uuid> newId;
    modify("Split",
           [&](State& s)
           {
               if (auto i = splitClipsAt(s.clips, beat, s.grid.secondsPerBeat()))
                   newId = s.clips[*i].id;
           });
    return newId;
}

void Edit::splitRange(BeatRange range)
{
    modify("Split",
           [&](State& s)
           {
               splitClipsAt(s.clips, range.start, s.grid.secondsPerBeat());
               splitClipsAt(s.clips, range.end, s.grid.secondsPerBeat());
           });
}

void Edit::deleteClips(const juce::Array<juce::Uuid>& ids)
{
    modify("Delete", [&](State& s) { std::erase_if(s.clips, [&](const Clip& c) { return ids.contains(c.id); }); });
}

void Edit::clearRange(BeatRange range)
{
    modify("Delete", [&](State& s) { removeRange(s.clips, range, s.grid.secondsPerBeat()); });
}

void Edit::deleteTime(BeatRange range)
{
    if (range.isEmpty())
        return;

    modify("Delete Time",
           [&](State& s)
           {
               removeRange(s.clips, range, s.grid.secondsPerBeat());
               shiftFrom(s.clips, range.end, -range.length());
           });
}

void Edit::duplicateTime(BeatRange range)
{
    if (range.isEmpty())
        return;

    modify("Duplicate Time",
           [&](State& s)
           {
               const auto spb = s.grid.secondsPerBeat();
               auto pieces = copyRange(s.clips, range, spb);
               splitClipsAt(s.clips, range.end, spb);
               shiftFrom(s.clips, range.end, range.length());

               for (auto& p : pieces)
               {
                   p.timelineStartBeats += range.length();
                   s.clips.push_back(p);
               }
           });
}

void Edit::insertSilence(BeatRange range)
{
    if (range.isEmpty())
        return;

    modify("Insert Silence",
           [&](State& s)
           {
               splitClipsAt(s.clips, range.start, s.grid.secondsPerBeat());
               shiftFrom(s.clips, range.start, range.length());
           });
}

void Edit::moveClip(const juce::Uuid& id, double newStartBeats)
{
    juce::Array<juce::Uuid> ids;
    ids.add(id);
    if (const auto* c = findClip(id))
        moveClips(ids, newStartBeats - c->timelineStartBeats);
}

juce::Array<juce::Uuid> Edit::placeClips(State& s, const juce::Array<juce::Uuid>& ids, double deltaBeats,
                                         bool keepOriginals)
{
    const auto spb = s.grid.secondsPerBeat();
    std::vector<Clip> placed;
    for (const auto& c : s.clips)
        if (ids.contains(c.id))
            placed.push_back(c);

    if (placed.empty())
        return {};

    // Don't let anything move before the start of the timeline.
    double earliest = placed.front().timelineStartBeats;
    for (const auto& c : placed)
        earliest = juce::jmin(earliest, c.timelineStartBeats);
    const auto delta = juce::jmax(deltaBeats, -earliest);

    if (!keepOriginals)
        std::erase_if(s.clips, [&](const Clip& c) { return ids.contains(c.id); });

    juce::Array<juce::Uuid> placedIds;
    for (auto& c : placed)
    {
        if (keepOriginals)
            c.id = juce::Uuid();
        c.timelineStartBeats += delta;
        removeRange(s.clips, {c.timelineStartBeats, clipEnd(c, spb)}, spb);
        placedIds.add(c.id);
    }

    for (auto& c : placed)
        s.clips.push_back(c);
    return placedIds;
}

void Edit::moveClips(const juce::Array<juce::Uuid>& ids, double deltaBeats)
{
    modify("Move", [&](State& s) { placeClips(s, ids, deltaBeats, false); });
}

juce::Array<juce::Uuid> Edit::copyClips(const juce::Array<juce::Uuid>& ids, double deltaBeats)
{
    juce::Array<juce::Uuid> copies;
    modify("Copy", [&](State& s) { copies = placeClips(s, ids, deltaBeats, true); });
    return copies;
}

void Edit::trimClipStart(const juce::Uuid& id, double newStartBeats)
{
    modify("Trim Clip",
           [&](State& s)
           {
               const auto spb = s.grid.secondsPerBeat();
               auto it = std::find_if(s.clips.begin(), s.clips.end(), [&](const Clip& c) { return c.id == id; });
               if (it == s.clips.end())
                   return;

               auto c = *it;
               s.clips.erase(it);

               const auto earliest = juce::jmax(0.0, c.timelineStartBeats - c.sourceStartSeconds / spb);
               const auto latest = clipEnd(c, spb) - minClipBeats;
               const auto start = juce::jlimit(earliest, latest, newStartBeats);

               c.sourceStartSeconds = juce::jmax(0.0, c.sourceStartSeconds + (start - c.timelineStartBeats) * spb);
               c.timelineStartBeats = start;

               removeRange(s.clips, {c.timelineStartBeats, clipEnd(c, spb)}, spb);
               s.clips.push_back(c);
           });
}

void Edit::trimClipEnd(const juce::Uuid& id, double newEndBeats)
{
    modify("Trim Clip",
           [&](State& s)
           {
               const auto spb = s.grid.secondsPerBeat();
               auto it = std::find_if(s.clips.begin(), s.clips.end(), [&](const Clip& c) { return c.id == id; });
               if (it == s.clips.end())
                   return;

               auto c = *it;
               s.clips.erase(it);

               const auto earliest = c.timelineStartBeats + minClipBeats;
               const auto latest = c.timelineStartBeats + (sourceLengthSeconds - c.sourceStartSeconds) / spb;
               const auto end = juce::jlimit(earliest, juce::jmax(earliest, latest), newEndBeats);

               c.sourceEndSeconds = c.sourceStartSeconds + (end - c.timelineStartBeats) * spb;

               removeRange(s.clips, {c.timelineStartBeats, clipEnd(c, spb)}, spb);
               s.clips.push_back(c);
           });
}

void Edit::setClipSourceRange(const juce::Uuid& id, double sourceStartSeconds, double sourceEndSeconds)
{
    modify("Change Clip Region",
           [&](State& s)
           {
               const auto spb = s.grid.secondsPerBeat();
               auto it = std::find_if(s.clips.begin(), s.clips.end(), [&](const Clip& c) { return c.id == id; });
               if (it == s.clips.end())
                   return;

               auto c = *it;
               s.clips.erase(it);

               const auto minSeconds = minClipBeats * spb;
               c.sourceStartSeconds =
                   juce::jlimit(0.0, juce::jmax(0.0, sourceLengthSeconds - minSeconds), sourceStartSeconds);
               c.sourceEndSeconds =
                   juce::jlimit(c.sourceStartSeconds + minSeconds,
                                juce::jmax(c.sourceStartSeconds + minSeconds, sourceLengthSeconds), sourceEndSeconds);

               removeRange(s.clips, {c.timelineStartBeats, clipEnd(c, spb)}, spb);
               s.clips.push_back(c);
           });
}

void Edit::setClipGain(const juce::Uuid& id, float gainDb)
{
    modify("Clip Gain",
           [&](State& s)
           {
               for (auto& c : s.clips)
                   if (c.id == id)
                       c.gainDb = juce::jlimit(-70.0f, 24.0f, gainDb);
           });
}

void Edit::setClipName(const juce::Uuid& id, const juce::String& name)
{
    modify("Rename Clip",
           [&](State& s)
           {
               for (auto& c : s.clips)
                   if (c.id == id)
                       c.name = name;
           });
}

void Edit::setClipColour(const juce::Uuid& id, juce::Colour colour)
{
    modify("Clip Colour",
           [&](State& s)
           {
               for (auto& c : s.clips)
                   if (c.id == id)
                       c.colour = colour;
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

} // namespace gedit::model
