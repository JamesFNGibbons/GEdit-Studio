# Getting started

## Installing

GEdit Studio is early software and is currently built from source. There are no packaged downloads yet.

You need CMake 3.22 or later and a C++20 compiler (Xcode or the Command Line Tools on a Mac). Ninja is optional but
recommended.

```sh
cmake -S . -B build -G Ninja
cmake --build build
open "build/GEditStudio_artefacts/Debug/GEdit Studio.app"
```

The first build downloads JUCE, so it needs an internet connection and takes a while. The
[README](../../README.md#building) has more options.

## The first launch

The window opens empty. To start, do either of these:

- Drag an audio file onto the arrangement (the big area in the middle).
- Choose **File > Open...** (⌘O) and pick an audio file or a `.gedit` project.

Any format the app can decode will work, including WAV, AIFF, FLAC and MP3.
If you already have an edit open, a file you open or double-click is added as a new track.

Files are loaded in the background, so the window stays usable. The status bar at the bottom shows "Loading...".
Press **Esc** to cancel a load.

Once the track is in, the app works out its tempo, the position of bar 1 and its key. You'll see something like
"Detected 124.00 BPM, bar 1 at 0:00.215" in the status bar. See [Tempo and grid](tempo-and-grid.md).

<!-- screenshot: the empty window on first launch -->

## Settings

Choose **GEdit Studio > Settings...** (⌘,) to open the Settings window. Changes apply straight away and are
remembered.

- **General**: whether a file's tempo and key are detected when you load it, and how often unsaved work is
  autosaved for crash recovery (or turn autosave off).
- **Audio**: the device the app plays through (built-in speakers, headphones or an audio interface), its output
  channels, sample rate and buffer size. **Test** plays a short tone. The line at the top shows the device in use
  and its latency. If you hear clicks or dropouts, raise the buffer size. If the saved device isn't connected
  next time, the app uses the default output.
- **Models**: the stem separation models, the space they use, GPU acceleration, and the setup wizard. See
  [Stems](stems.md#managing-the-models).

## A tour of the window

<!-- screenshot: the Studio section with a track loaded, each area labelled -->

**Control bar** (top). Everything about time and playback:

- Tap tempo, the tempo field (drag it, or double-click to type), and the halve and double buttons
- The metronome
- **Q** (quantise) and the grid size next to it, and **XF** (crossfade drops)
- The position display in bars.beats.sixteenths, and play, stop and loop
- Loop start and length
- The section switcher, the follow button, a CPU meter, the output level meter and the master's loudness (integrated LUFS and true peak)

**Browser** (left). Places, a folder tree and a search field (⌘F). Double-click a file to load it, or drag it onto
the arrangement. Turn on the headphones button to hear files as you select them. Press Space or Esc to stop a
preview.

**Overview** (top, optional). The whole mix drawn from the same renderer as playback and export, coloured by
frequency: red for lows, green for mids and blue for highs. A red line marks the first beat of every bar, so you can
check at a glance that your edit stays in time. Show or hide it with ⌘⌥O.

**Arrangement** (middle). A bar ruler with the loop brace, then your tracks with their clips and waveforms. Each
track has a header on the right with its name, colour, activator (mute), solo, volume, pan and meter.

**Clip detail** (bottom). Two tabs:

- **Clip**: the selected clip's name, colour and gain, its source tempo, its start and end, the "Set 1.1.1" button
  and nudge buttons. Below that is a zoomable sample editor with a marker for bar 1.
- **Restore**: analyse and clean up the track's audio. See [Restore](restore.md).

**Devices** (bottom, in place of the clip detail). The selected track's device chain, or the master's, with a
browser of effects to drag in. Press **⇧Tab** (or ⌘⌥D) to swap between the devices and the clip detail. See
[Devices and effects](devices.md).

**Mixer** (bottom, in place of the clip detail). A channel strip for every track, plus the master. Press **Tab** (or
⌘⌥M) to swap between the mixer and the clip detail.

**Status bar** (very bottom). Rest the mouse over any control and the status bar explains what it does. Every
control also has a tooltip.

Show or hide panels from the **View** menu: the browser (⌘⌥B), the clip detail (⌘⌥L), the mixer and the overview.

## Sections

The section switcher in the control bar changes which part of the app you are looking at. Choose one there or press
⌘⌥1 to ⌘⌥6.

| Section | Shortcut | State |
| --- | --- | --- |
| Studio | ⌘⌥1 | Available. This is where you edit. |
| Stems | ⌘⌥2 | Available. Split a track into stems. See [Stems](stems.md). |
| Restore | ⌘⌥3 | Available. Every track's quality at a glance, Analyse All and Restore All. See [Restore](restore.md). |
| Master | ⌘⌥4 | Available. Loudness, the Mastering Assistant and A/B. See [Mastering](mastering.md). |
| Library | ⌘⌥5 | Coming in a later release |
| Export | ⌘⌥6 | Coming in a later release |

Library and Export show a "coming soon" panel for now. Playback carries on and your selection is kept when you
switch, and the app reopens in the section you left it in. To export today, use **File > Export Audio...**
(⌘⇧R). See [Export](export.md).

Next: [Your first edit](first-edit.md).
