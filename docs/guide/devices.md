# Devices and effects

Every track has a **device chain**, and so does the master. A chain is a row of effects ("devices") that the audio
runs through, left to right, like Ableton's device view. Track chains run before the track's fader. The master chain
runs after the master volume, and is the chain the [Mastering](mastering.md) assistant builds.

![The device view: the effects browser and a track's device chain](../screenshots/devices.png)

## Open the device view

The device view takes the place of the clip detail at the bottom of the Studio.

- Press **⇧Tab** (or ⌘⌥D), or choose **View > Devices**. ⇧Tab again swaps back to the clip detail.
- It shows the **selected track's** devices. To see the master's, click the master strip in the mixer.
- A track with devices shows an orange **FX** badge on its header. Clicking it, or dropping a device on a track header, opens it too.
- From the **Master** section, **Show Devices** opens the master chain.

The header reads "*Track* · Devices". On the master it also has an **A/B** switch, the loudness readout and a gain
reduction meter.

<!-- screenshot: the device view with the browser on the left and a master chain -->

## Add a device

The **AUDIO EFFECTS** browser on the left of the device view lists the devices by category. Collapse it with its
arrow when you need the room.

- **Drag** a device into the chain. A bar shows where it will go.
- **Double-click** a device to add it to the chain on show.
- **Drag** a device onto a **track header** to add it to that track.
- Or click **+** in the chain for a menu of every device.

On the master, the **+** menu also offers **Mastering Chain (EQ, Compressor, Multiband, Width, Saturation,
Limiter)** while the chain is empty: a sensible starting chain in one click.

## Work with devices

- **Reorder**: drag a device by its title bar.
- **Switch off**: click its power button. A switched-off device passes the audio through untouched.
- **Remove**: click **×**.
- **Change a setting**: drag a knob up or down. Hold Shift for fine steps, and double-click to reset it. Rest the
  mouse on a knob to see its range and default.

Everything here can be undone with ⌘Z, and the chains are saved with the project.

## The devices

### EQ

An 8-band parametric EQ. Each band can be **Bell**, **Low Shelf**, **High Shelf**, **Low Cut**, **High Cut** or
**Notch**, with a frequency (10 Hz to 22 kHz), gain (±30 dB) and Q. The cut filters have a **Slope** of 12, 24 or 48
dB/oct. Each band can work on **Stereo**, **Mid** or **Side**, so you can, say, cut low end from the sides only.
**Output** sets the level after the EQ.

All the bands start switched off. The EQ card has a small graph you can drag on. The bigger editor in the Master
section is easier to use: see [The EQ editor](mastering.md#the-eq-editor).

### Compressor

| Control | What it does |
| --- | --- |
| **Threshold**, **Ratio**, **Knee** | Where compression starts and how hard it squeezes (defaults -18 dB, 4:1, 6 dB) |
| **Attack**, **Release**, **Auto Release** | How fast it grabs and lets go. Auto Release follows the music. |
| **Makeup**, **Auto Makeup** | Turns the result back up |
| **Mix** | Blends in the uncompressed signal (parallel compression) |
| **Lookahead** | Up to 10 ms, so it can catch fast transients |
| **Stereo Link** | How much the two channels share one gain |
| **Detector** | **Peak** or **RMS** |
| **Side-chain HPF** | Stops the bass pumping the compressor (up to 500 Hz, Off by default) |

### Multiband Compressor

Three bands (Low, Mid and High) split at the **Low/Mid Crossover** (default 120 Hz) and **Mid/High Crossover**
(default 2.5 kHz). Each band has its own Threshold, Ratio, Attack, Release and Makeup, plus **Solo** to hear it alone
and **Bypass**. **Knee** and **Output** are shared.

### Stereo Width

- **Width**: 0% is mono, 100% is unchanged, up to 200% for wider.
- **Bass Mono**: makes everything below this frequency mono (Off by default), so the low end hits the same on every
  system.
- **M/S Balance**: tilts the balance towards the middle or the sides.

### Saturation

Warmth and density. **Type** is **Tape**, **Tube** or **Soft Clip**, with **Drive**, **Mix** and **Output**.
**Oversampling** (2x or 4x) keeps it clean of aliasing.

### Limiter

A true-peak limiter, normally the last device on the master.

- **Ceiling**: the highest the peaks may go, in dBTP (default -1.0 dBTP).
- **Gain**: pushes the level into the limiter.
- **Release** and **Auto Release** (on by default).
- **Lookahead** (1 to 5 ms) and **Stereo Link**.

### Gain

A utility device with **Gain** (down to silence) and **Pan**.

## Things to know

- **Delay:** the Compressor's lookahead, the Limiter and Saturation delay the audio slightly. On the master this is
  compensated when you export, but not during playback. On a track it isn't compensated yet, so a track with these
  devices plays a few milliseconds late against the others, in playback and in exports.
- Devices can be dropped on a **track header**, but not yet on a track's lane in the arrangement
  ([#79](https://github.com/JamesFNGibbons/GEdit-Studio/issues/79)).
- A project saved with a device this build doesn't have keeps its settings, and the device passes the audio through.
- Creative effects (filters, reverb, delay), automation and plugins come in v2.1.

Next: [Mastering](mastering.md).
