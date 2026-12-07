# Your first edit

In this walkthrough you will take one track, cut out a section, repeat another, add a fade, set a loop and export
the result. Pick a track with a clear, steady beat, ideally a dance track. Anything with a live drummer will be
harder to line up.

## 1. Load the track

Drag the file onto the arrangement, or double-click it in the browser. It appears as a clip on a new track. Press
**Esc** if you change your mind while it's loading.

<!-- screenshot: a freshly loaded track in the arrangement -->

## 2. Check the BPM and bar 1

The app detects both for you. Look at the status bar for the result, and at the tempo in the control bar.

1. Press **Space** to play from the start, and switch the **metronome** on (⌘⇧M).
2. Listen. Do the clicks sit on the beat of the music, and does the bar's first click land on a downbeat?
3. If the tempo sounds right but the clicks drift, the BPM is probably a few hundredths out. Type a more exact value
   in the tempo field.
4. If the clicks run at half or double speed, use **÷2** or **×2**.
5. If the tempo is right but bar 1 is in the wrong place, drag the **1.1.1** marker in the clip detail's sample
   editor onto the first strong downbeat. **Set 1.1.1** puts bar 1 at the clip's own start, which is handy when
   the clip already begins on a downbeat, and the nudge buttons (◀ ▶) move the grid by 10 ms (hold Shift for 1 ms).

If any of this goes wrong, ⌘Z undoes it. [Tempo and grid](tempo-and-grid.md) explains each tool in more detail.

<!-- screenshot: the clip detail with the 1.1.1 marker on the first downbeat -->

## 3. Chop on the grid

Make sure **Q** (quantise) is on. It is by default. Set the grid size next to it to **1 Bar**. Everything you
select, move or trim now snaps to whole bars.

Say you want to remove a breakdown:

1. Drag across the empty part of the track lane (or the clip body) to select time, from the start of the breakdown
   to the start of the next drop. The selection snaps to bar lines.
2. Press **⌘⇧Delete** (Delete Time). The selected time is removed and the audio after it moves up to close the gap.

Play across the join. Because both sides were cut on bar lines, it should stay in time. Cuts get a 3 ms fade so
they don't click.

Other useful cuts:

- Click once to place the insert marker, then press **⌘E** to split the clip there.
- Select a bar or two and press **⌘D** to repeat it straight after itself. Do it a few times to extend a loop-friendly
  section.

## 4. Rearrange

Drag a clip by its **title bar** to move it. Hold **⌥** while dragging to copy it instead. Clips snap to the grid
while quantise is on; hold **⌘** while you drag to move freely just once.

To use a section somewhere else, select it, press **⌘C**, click where it should go and press **⌘V**.

Drag a clip's left or right edge to trim it.

## 5. Add a fade

The little squares at the top corners of a clip are fade handles. Hover over a clip to see them. Drag the right
one leftwards to make a fade-out, or the left one rightwards for a fade-in.

Where two clips touch, their fades overlap into a **crossfade**. Right-click a clip to choose **Linear** or
**Equal Power** for each fade. See [Editing](editing.md#fades-and-crossfades).

<!-- screenshot: a clip with a fade-out handle being dragged -->

## 6. Set a loop

Select a few bars and press **⌘L** to set the loop to the selection and switch it on. Press Space and the loop
repeats. Press **⌘⇧L** to turn the loop on or off. The loop brace sits in the bar ruler, and you can drag its ends.

## 7. Export

1. Choose **File > Export Audio...** (⌘⇧R).
2. Under **Render** pick **Whole arrangement**. (**Loop** and **Selection** are there too.)
3. Choose a format. **WAV 24-bit** is a good default, or **MP3** to share quickly.
4. Click **Choose...** to pick the file name and folder, then click **Export**.

The dialog shows progress. When it finishes, you have your edit. [Export](export.md) covers every option.

<!-- screenshot: the export dialog -->

## 8. Save your work

Press **⌘S** and save a `.gedit` project, so you can come back to the edit later. See [Projects](projects.md).

Where next? [Editing](editing.md) has the full set of tools, and [Keyboard shortcuts](shortcuts.md) will speed you
up.
