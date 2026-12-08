# Mastering

The **Master** section (⌘⌥4) is where you finish an edit: check its loudness, let the Mastering Assistant suggest a
chain, fine-tune it and compare it against the unmastered mix. Everything it does lives on the **master device
chain**, the same chain you see in the [device view](devices.md), so you can also build or tweak a master by hand.

![The Master section: calibrated waveform, loudness meters and the Mastering Assistant](../screenshots/master.png)

<!-- screenshot: the Master section with the loudness readouts, waveform, A/B and the assistant -->

## The layout

- **Top**: five loudness readouts.
- **Middle**: the master waveform.
- **Below it**: the A/B switch and a loudness history.
- **Right**: the Mastering Assistant, then knobs for each master device and the EQ editor with a live spectrum.

## Loudness

The readouts measure the master after its devices, to the EBU R128 standard:

| Readout | What it means |
| --- | --- |
| **INTEGRATED** | The loudness of everything played since the meter was reset, in LUFS. Shown against the target. |
| **SHORT-TERM** | The last 3 seconds, in LUFS |
| **MOMENTARY** | The last 400 ms, in LUFS |
| **TRUE PEAK** | The highest peak, including the peaks between samples, in dBTP. Shown against the ceiling. |
| **RANGE** | Loudness range (LRA), in LU: how much the loudness moves between quiet and loud parts |

The readouts change colour as you get within 3 dB and then within 1 dB of the target, and true peak goes red if it
passes the ceiling.

The meter starts again by itself when you **press play from stop**, and when you change the master devices. To
start again by hand, click **Reset** or click the readouts. Play the whole track through to get a true integrated
reading.

Under the A/B switch, a strip shows the last two minutes of short-term loudness, with a dashed line at the target.

## The Mastering Assistant

1. **Pick a style**:

   | Style | Target | Character |
   | --- | --- | --- |
   | **Club** | -8 LUFS | Loud for the dancefloor, with a tight mono low end |
   | **Streaming** | -14 LUFS | Balanced for Spotify, Apple Music and YouTube |
   | **Loud & Punchy** | -9 LUFS | Forward and dense, with punchy compression and a little drive |
   | **Warm Vinyl** | -12 LUFS | A darker, warmer tilt with gentle saturation and mono bass |
   | **Transparent** | -14 LUFS | Minimal moves: small tone fixes and loudness, nothing you'd notice |
   | **Preserve Dynamics** | -14 LUFS | No added compression: gain and the limiter only |

2. **Adjust the targets** if you want to: **Target loudness** (-30 to -4 LUFS; double-click for the style's default)
   and **True-peak ceiling** (-6 to 0 dBTP; every style starts at -1 dBTP).
3. Click **Analyse & Suggest**. The assistant renders your mix (with the track devices, without the master's),
   analyses the whole thing and plans a chain: a few broad EQ moves of no more than 3 dB, compression to suit the
   style, bass mono and saturation where the style calls for them, and a limiter, then checks the loudness in up to
   three passes. **Cancel** stops it. Nothing changes until you apply it.
4. Read the **Suggested** summary, which explains each move in plain English.
5. Click **Apply to Master**. The suggestion **replaces the whole master chain** in one step, so ⌘Z puts back what
   was there before.

Then fine-tune it with the knobs, the EQ editor or the device view. **Show Devices** opens the master chain in the
Studio. If the master is empty, **Add Mastering Chain** adds the six mastering devices at their defaults for you to
set by hand.

## Compare: Original and Mastered

Click **Original** to hear the mix without the master devices, and **Mastered** to hear it with them. The switch is
a quick crossfade, so you can flick between them while it plays.

A louder master always sounds "better" at first, so **Level-matched** (on by default) turns the Original to the same
loudness as the Mastered version while you compare. The note under the buttons shows how much, for example
"Original turned +4.2 dB to match the master". That way you're judging the tone and the punch, not the volume.

The buttons are greyed out while the master has no devices.

## The master waveform

The waveform shows the whole master on a **fixed, calibrated scale**: the edge is always +1 dBFS, with a ruler on the
left (0, -1, -3, -6, -12 and -24 dBFS) and lines at 0 dBFS, -6 dBFS and the limiter's ceiling. Because the scale never
changes, you can see at a glance how hard a master is pushed. Anything at or over the ceiling is drawn red.

- It shows the **ORIGINAL** or **MASTERED** version, following the A/B switch.
- **Overlay** draws the mastered waveform over a ghost of the original.
- **dB** switches to a decibel scale (from +1 dBFS at the edge to -48 dBFS in the middle), which shows quiet parts
  better.
- **RGB** colours it by frequency: red for bass and kicks, green for mids and vocals, blue for hats and highs.
- The **GR** lane underneath shows how much the devices are turning the audio down. The shaded part is more than 3 dB.
- The readout shows the crest factor of what's on screen and the PLR (peak to loudness ratio) of the track.
- A **Heavily limited** warning appears when the PLR is under 8 dB, or more than a fifth of the track has over 6 dB of
  gain reduction. It's a sign the master is squashed: back off the limiter's gain or choose a lower target.

**Zoom and scroll:** the mouse wheel or a pinch zooms around the mouse. Shift+wheel or a sideways swipe scrolls, and
so does dragging. A click moves the playhead. Double-click to see the whole track again. You can also click or drag
the overview strip.

The waveform renders in the background a moment after each change, and fills in from the left as it goes, so you can
watch the new version appear over the old one.

## Knobs and the EQ editor

Below the assistant there is a section for each master device, in chain order: **EQ**, **Compressor**,
**Multiband**, **Width**, **Saturation** and **Limiter**. Each has a power button and the main knobs; the Compressor,
Multiband and Limiter also show their gain reduction. A device that isn't in the chain shows "Not in the master
chain" and an **Add** button.

Drag a knob up or down (Shift for fine steps), use the mouse wheel, or double-click to reset it. A few less common
settings, such as the Compressor's side-chain filter and lookahead, are only in the [device view](devices.md).

### The EQ editor

The EQ graph shows the live spectrum of the master: dim before the master devices and bright after them. **Tilt**
(on by default) slopes the analyser by 4.5 dB per octave, so a typical mix looks flat.

- Each band that's switched on is a numbered point. **Drag** it to change its frequency and gain.
- **Alt-drag** or use the **mouse wheel** over a point to change its Q (how wide it is).
- **Double-click** a point to reset its gain. **Double-click** empty space to switch on the next free band as a bell
  there.
- **Right-click** a point to change its **Type**, **Slope** and **Channels** (Stereo, Mid or Side), or to **Disable
  band (keep its settings)** or **Remove band (reset it)**.

## Export the master

The master chain is part of every export. To hit a loudness target exactly, use **Normalise loudness to** in the
export dialog: see [Export](export.md#normalise).

## Not done yet

- During playback there's no delay compensation, so devices with lookahead (the Limiter, the Compressor's Lookahead,
  Saturation) delay what you hear a little. Exports compensate for the master chain.
- Devices can't be dropped onto the arrangement lanes yet
  ([#79](https://github.com/JamesFNGibbons/GEdit-Studio/issues/79)).

Next: [Export](export.md).
