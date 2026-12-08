# Editing

This page covers the editing tools. The shortcuts are collected in [Keyboard shortcuts](shortcuts.md).

Two ideas to keep in mind:

- **Quantise** (Q, ⌘4) is on by default, so selections, moves and trims snap to the grid. Hold ⌘ while dragging to
  bypass it once. See [Tempo and grid](tempo-and-grid.md#quantise).
- Everything you do can be undone with ⌘Z.

## Selecting

- **Click** in a clip's body or in empty lane space to place the **insert marker**. Playback starts from here.
- **Drag** in a lane to select a span of **time**.
- **Click a clip's title bar** to select the clip.
- **⌘A** selects the whole arrangement. **Esc** clears the selection.
- **Click a track header** to select that track. Paste goes to the selected track. Drag headers to reorder tracks.

<!-- screenshot: a time selection across two tracks -->

## Split

**⌘E** splits at the insert marker, or at the edges of a time selection. It applies to the **selected tracks**.
To split just one clip, right-click it and choose **Split**.

## Cut, copy and paste

- **⌘X** and **⌘C** cut or copy the time selection or the selected clips.
- **⌘V** pastes at the insert marker, or at the start of a time selection. Paste again to append another copy straight
  after the last one.

## Duplicate

**⌘D** repeats the selection straight after itself. It is the fastest way to extend a loop.

It only touches what you selected: selected clips are copied after themselves on their own tracks, and a time
selection is copied on the tracks it covers. The copy replaces whatever was after it on those tracks, and nothing
moves, so every track stays in time.

## Delete, delete time and insert time

These three do different things:

| Command | Shortcut | What happens |
| --- | --- | --- |
| Delete | Delete | Removes the selected clips, or clears the selected time and leaves a gap. If tracks are selected instead, deletes the tracks. |
| Delete Time | ⌘⇧Delete | Removes the selected time **and closes the gap**. |
| Insert Silence | ⌘I | Inserts empty time as long as the selection. |

Delete Time and Insert Silence apply to **every track**, so the tracks stay in step. Split and Duplicate apply to the
selected tracks only.

## Moving and trimming clips

- **Drag a clip by its title bar** to move it. You can drop it on another track too. Hold **⌥** while dragging to
  copy it instead.
- **Drag a clip's left or right edge** to trim it.
- In the clip detail, the **Start** and **End** boxes set which part of the source the clip plays.
- Cuts get a 3 ms fade automatically, so they don't click.

## Clip gain, name and colour

Select a clip, then use the clip detail:

- **Gain**: drag the box, or double-click to type. It goes from -70 to +24 dB. Right-click the clip and choose
  **Reset Gain** to go back to 0 dB.
- **Name**: double-click it to rename. You can also use the clip's right-click menu.
- **Colour**: click the swatch, or right-click the clip and pick **Colour**.

## Fades and crossfades

<!-- screenshot: a crossfade between two clips -->

Every clip has a fade-in and a fade-out. Hover over a clip and you'll see a small **square handle** at each top
corner of the waveform.

- **Drag the left handle right** to set the fade-in length. **Drag the right handle left** to set the fade-out.
- Lengths snap to the grid while quantise is on. Hold **⌘** to drag freely.
- **Right-click the clip** and choose **Fade In Curve** or **Fade Out Curve**. **Linear** is a straight ramp and
  **Equal Power** keeps the loudness steadier through a blend between two clips.
- **Remove Fades** in the same menu clears both.

### Crossfades

A **crossfade** is two fades that overlap where one clip meets the next. There are two ways to make one:

1. **Drag the fade handles** of two clips that touch. Where the clip meets its neighbour, the two fades blend into
   a crossfade across the join, and both curves are drawn.
2. **Switch on XF** in the control bar (crossfade drops, off by default). Now a clip you drag over the end or
   start of another crossfades into it, and the overlap becomes the fade. With XF off, a dropped clip simply
   overwrites what is under it.

## Tracks

- **⌘T** adds an empty audio track below the selected one. You can also right-click below the last track.
- Drop another audio file onto the arrangement to add it as a **new track**. Drop it onto a track to put the new one
  below it, or under the last track to add it at the end. Bar 1 of the file lands on the bar where you drop it.
- **Delete** a track by selecting its header and pressing Delete, or with **Create > Delete Track**, or by
  right-clicking its header.
- **Double-click a track name** to rename it. Click the swatch to change its colour.
- Each header has an **activator** (click to mute), **solo**, **volume**, **pan** and a level meter.
  **⌘-click Solo** to solo only that track.
- Drag a track's bottom edge to make it taller or shorter (double-click the edge to reset), or hold **⌥** and scroll
  over it. **⌘⌥H** fits all the tracks into the view.
- Right-click a clip or a track header for **Separate Stems…** (see [Stems](stems.md)) and **Restore…**, **Use
  Original** and **Use Restored** (see [Restore](restore.md)).
- A track with effects shows an **FX** badge; click it to open its devices (see [Devices and effects](devices.md)).

## The mixer

Press **Tab** (or ⌘⌥M) to swap the clip detail for the mixer. It has a channel strip for every track, with name,
fader, pan, activator, solo and meter, and the master volume and meter. Double-click a fader to return it to 0 dB,
and a pan knob to centre it. Click the master strip to show the master's devices.

<!-- screenshot: the mixer -->

## Zooming and following

- **=** and **-** zoom in and out. **⇧Z** fits the whole arrangement.
- **⌘⌥=**, **⌘⌥-** and **⌘⌥0** make the waveforms taller or shorter, or reset them. ⌘⌥+scroll works too.
- **Follow** (⌘⇧F) scrolls the view to keep the playhead in sight.

## Undo and redo

**⌘Z** undoes and **⌘⇧Z** (or ⌘Y) redoes. The Edit menu names what will be undone, such as "Undo Fade In". A drag
that changes something continuously, such as a fade or a gain, is one undo step, not hundreds.

Next: [Stems](stems.md).
