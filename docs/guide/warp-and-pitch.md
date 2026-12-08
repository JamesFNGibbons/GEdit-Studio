# Warp and pitch

Warping keeps a clip in time with the project tempo, so you can mix a 120 BPM record into a 128 BPM edit without it
drifting. Pitch shifting moves a clip up or down in key without changing its speed. Both use
[Rubber Band](https://breakfastquay.com/rubberband/), and the export renders with its highest-quality engine.

Everything here lives in the **Warp / Pitch** box in the clip detail view: select a clip, then pick the **Clip** tab at
the bottom of the Studio section.

## Warp a clip to the project tempo

1. Make sure the clip's file has a tempo. GEdit Studio detects it when you add the file (see
   [Tempo and grid](tempo-and-grid.md)), and the Warp button's tooltip shows the original BPM it will stretch from.
2. Turn on **Warp**.
3. Change the project BPM. A warped clip keeps its place in bars and beats and is stretched to the new tempo. An
   unwarped clip keeps playing at its own speed, as before.

New clips start unwarped, and projects from before warping existed open with every clip unwarped, so they sound exactly
as they did. The first time you change the tempo while some clips aren't warped, GEdit Studio offers to
**Warp All Clips**. That warps them as if Warp had been on before the change, so they keep their bars and beats, and
it's one undo step. The suggestion appears only once.

## Transpose

- **Transp** moves the clip in semitones, from −24 to +24.
- **Detune** fine-tunes it in cents (hundredths of a semitone), from −50 to +50.
- **Formants** keeps voices sounding natural when the pitch moves. Turn it on for vocals, off for drums and synths.
- **Key** shows the clip's key after the transposition, with its Camelot code, so you can match keys for a mashup.

Double-click a box to reset it. The clip stays in time whatever its pitch.

## Warp markers: fix drifting tempo

Live drummers and vinyl rips drift: the tempo wanders a little from bar to bar, so no single BPM lines the track up
with the grid. Warp markers pin points in the audio to beats on the grid, and the audio between them is stretched to
fit.

The quick way:

1. Turn on **Warp** for the clip.
2. Press **Auto-Warp** in the Warp / Pitch box. GEdit Studio follows the real beats through the track and places a
   marker on each bar, so every downbeat lands on the grid.
3. For heavy drift, right-click the waveform in the sample editor and choose **Auto-Warp Every Beat (Heavy Drift)**,
   which places a marker on every beat.

By hand, in the sample editor (the waveform in the clip detail view):

| Action | What it does |
| --- | --- |
| Double-click | Add a marker, snapped to a nearby transient |
| Drag a marker | Move its beat; the audio either side stretches. It snaps to the grid; hold ⌘ to move it freely |
| ⌥-drag a marker | Slide the audio under it, keeping its beat |
| Right-click a marker | **Delete Warp Marker** |
| Right-click elsewhere | **Auto-Warp from Beats**, **Auto-Warp Every Beat (Heavy Drift)**, **Clear Warp Markers**, **Zoom to Fit** |
| ⇧-double-click or ⇧Z | Zoom to fit (double-click alone now adds a marker) |

Markers are the yellow handles along the top of the waveform. Faint lines show transients and beats as a guide, and
warped clips show small ticks at their markers in the arrangement. **Clear** in the Warp / Pitch box removes every
marker, and the clip goes back to a steady stretch from its original tempo. Every marker edit can be undone.

## Good to know

- Up to eight stretched clips play at once with full quality. Beyond that, extra clips play varispeed (speed and
  pitch change together) rather than going silent. Export has no such limit.
- Re-analysing a file (for example after changing its BPM) re-stretches the clips that play it.

Next: [Stems](stems.md).
