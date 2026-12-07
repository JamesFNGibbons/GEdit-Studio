# Tempo and grid

Everything in GEdit Studio snaps to a **beat grid**, a map of where the bars and beats fall in your audio. If the
grid is right, your cuts are in time. If it's wrong, nothing lines up. Spend a minute checking it on every new track.

The grid has two numbers: the **BPM** (how fast) and **bar 1** (where the first downbeat is).

## Detection

When you load a track, the app analyses it in the background and sets the BPM and bar 1 for you. It also finds the
key and shows it in Camelot notation as well. The result appears in the status bar, for example:

> Detected 124.00 BPM, bar 1 at 0:00.215

Detection can say two other things:

- **"low confidence, grid not changed"**: it found a tempo but isn't sure, so it left the grid alone. Set it by
  hand.
- **"No steady beat found: set the BPM and bar 1 by hand"**: typical for tracks with a free tempo, such as live
  recordings or some old records.

The grid is only changed if you haven't touched it while the analysis was running. Detection on load doesn't count
as an unsaved change, and ⌘Z undoes it.

To run detection again, choose **Edit > Detect Tempo and Key**. It analyses the selected clip's file, or the first
file if no clip is selected.

## Fixing the BPM

Use the **tempo field** in the control bar (drag up or down to change it, hold Shift for fine steps, or
double-click to type a value), or the **BPM** box in the clip detail, which sets that file's own tempo.

- **÷2** and **×2** fix the common mistake where the detected tempo is half or double the real one.
- **Tap tempo**: click the tap button in time with the music. It averages the last four taps.
- Turn on the **metronome** (⌘⇧M) and listen. If the clicks slowly drift off the beat over a long track, the BPM is
  a little out. Nudge it by a hundredth or two.

## Fixing bar 1

Bar 1 is the position of the first downbeat, the "one" of the first bar. It is shown in the sample editor as a
marker tagged **1.1.1**.

- Drag the **1.1.1** marker onto the first strong downbeat. Zoom the sample editor in to be exact.
- **Set 1.1.1** puts bar 1 at the start of the selected clip.
- The **◀** and **▶** buttons nudge the grid 10 ms earlier or later. Hold Shift for 1 ms.

Every source file keeps its own grid, so clips you have chopped from a file stay in time with it wherever you move
them. When you add another file as a new track, its bar 1 lands on the bar you dropped it at.

## Quantise

**Quantise** (the **Q** button, ⌘4) is on by default. While it is on, these all snap to the grid size chosen next
to it:

- Time selections
- Clip moves and trims
- The loop brace
- The insert marker
- Region handles in the sample editor
- Fade lengths

Grid sizes are **1 Bar**, **1/2**, **1/4**, **1/8**, **1/16** and **1/32** (1/4 is one beat in 4/4).

Hold **⌘** while dragging to bypass quantise for that one drag. Turn it off altogether with the **Q** button or ⌘4
when you need to work freely.

<!-- screenshot: the control bar with Q on and the grid size menu open -->

Next: [Editing](editing.md).
