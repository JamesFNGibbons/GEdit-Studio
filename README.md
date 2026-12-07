# GEdit Studio

An open-source workstation for **DJ edits, extended mixes, mashups and remixes**, and for **restoring older music**.
It combines an Ableton-style arrangement view, DJ editing tools and a restoration suite, with AI stem separation,
restoration and mastering planned. It is not a full DAW: it aims to be the best tool for those jobs.

Built in C++20 with [JUCE](https://juce.com). Licensed GPL-3.0-or-later.

| Create | Restore | Master |
|---|---|---|
| Edits, extended mixes, mashups, stems and remixes | Repair vinyl, tape, old MP3s and damaged recordings | Professional tone and loudness, without forcing one loudness on everything |

Restore an old record, split it into stems, build the edit and master it, all in one workflow.

## Status

GEdit Studio is in **v1.0 Foundation**: early, but usable for single-track DJ edits. Multitrack arrangement
and a mixer view are in progress. [ROADMAP.md](ROADMAP.md) has the full plan, and the
[project board](https://github.com/users/JamesFNGibbons/projects/3) shows what's being worked on.

What works today:

- **Arrangement editing** in the style of Ableton's arrangement view: a beat grid with quantise and snapping,
  split, cut/copy/paste, duplicate, delete and insert time, trims, clip gain and colour, a loop region,
  and full undo/redo
- **Automatic tempo, downbeat and key detection** when you load a track (shown in Camelot notation too),
  running in the background
- **Project files** (`.gedit`) that find their audio again after a move, plus **autosave and crash recovery**
- **Audio export** to WAV, AIFF or FLAC (16/24/32-bit float), for the whole arrangement, the loop or a selection
- **Browser** with places, search and preview
- **Playback engine** with sample-accurate looping, anti-click fades and a metronome

### Release plan

| Release | Focus |
|---|---|
| **v1.0 Foundation** | Multitrack arrangement, mixer, editing, project files, export, background jobs |
| **v1.1 Tempo & Key** | Beat and key analysis, time stretching and pitch shifting |
| **v1.2 Stems** | AI stem separation (vocals, drums, bass, instruments) |
| **v1.3 Restore** | De-click, de-crackle, de-hiss, de-hum, de-clip, restoration presets, A/B |
| **v1.4 Master** | Loudness metering, EQ, dynamics, limiter, mastering assistant |
| **v2.0 DJ Production** | Extended intros and outros, loop extension, transitions, mashups, cue export |
| **v2.1 Effects & Plugins** | Creative effects, device chains, automation, VST3, MIDI |
| **v3.0 Library** | Music library, metadata, duplicates, quality checks, batch processing |

## Using it

The layout follows Ableton Live's arrangement view:

- **Control bar**: tap tempo, tempo field (drag or type), ÷2/×2, metronome, quantise + grid size, bars.beats.16ths
  position, play/stop/loop, loop start/length, the section switcher, follow, CPU and output meter
- **Sections** (switcher in the control bar, ⌘⌥1–⌘⌥6): **Studio** is the editing layout described below;
  **Stems**, **Restore**, **Master**, **Library** and **Export** are coming in later releases. The transport keeps
  running and your selection is kept when you switch, and the app reopens in the section you left it in
- **Browser** (left): places, folder tree, search (⌘F), drag files onto the arrangement or double-click
  to load (into an edit that already has audio, the file is added as a new track). Turn on the headphones toggle to preview files when you select them (Space or Esc stops a preview)
- **Overview** (top, ⌘⌥O): the rendered mix, from the same renderer as playback and export, lined up with
  the arrangement's timeline and zoom. Coloured by frequency (red lows, green mids, blue highs) with a red line
  on every bar's first beat (brighter on 4/8/16-bar phrases), so you can check the edit is in time throughout.
  Drag the bar below it to change its height
- **Arrangement**: bar ruler with loop brace, stacked audio tracks with coloured clips and waveforms, a header per
  track on the right (name, colour, track activator, solo, volume, pan, meter), min:sec ruler
- **Clip detail** (bottom): clip name, colour and gain; sample BPM, region, "Set 1.1.1" and nudge;
  a zoomable sample editor with draggable region handles and a 1.1.1 grid marker
- **Mixer** (bottom, Tab or ⌘⌥M, in place of the clip detail): a channel strip per track (fader, pan, activator, solo,
  meter) and the master output meter
- **Status bar**: explains whatever control is under the mouse

### Workflow

1. Drop a track on the arrangement (or double-click it in the browser). Drop more files to add tracks: onto a
   track puts the new one below it, under the last track adds it at the end; bar 1 of the file lands on the bar
   you drop it at.
2. The BPM, bar 1 and key are detected automatically (the status bar shows the result; ⌘Z undoes it). If
   the detection is off, set the BPM (or use ÷2 / ×2) and drag the 1.1.1 marker in the clip detail view onto the
   first downbeat. Edit > Detect Tempo and Key runs it again.
3. Chop on the grid and rearrange. With **Quantise** on (the **Q** button, on by default, ⌘4), selections,
   clip moves and trims, the loop brace, the insert marker and region handles all snap to the grid size
   chosen next to it, so every cut stays in time. Hold ⌘ while dragging to bypass it once.

| Action | Shortcut |
| --- | --- |
| Open project or audio / save / save as | ⌘O / ⌘S / ⌘⇧S |
| Export audio | ⌘⇧R |
| Play from insert marker / stop | Space |
| Continue from stop point | Shift+Space |
| Split at marker or selection | ⌘E |
| Duplicate selection | ⌘D |
| Cut / copy / paste (paste lands at the insert marker; paste again to append) | ⌘X / ⌘C / ⌘V |
| Delete clips / clear selected time / delete selected tracks | Delete |
| Insert audio track / delete track | ⌘T (or right-click below the last track) / Edit > Delete Track (or right-click a track header) |
| Delete time (close the gap) | ⌘⇧Delete |
| Insert silence | ⌘I |
| Loop selection / toggle loop | ⌘L / ⌘⇧L |
| Select all / deselect | ⌘A / Esc |
| Quantise on/off | ⌘4 |
| Undo / redo | ⌘Z / ⌘⇧Z |
| Zoom in / out / fit | = / - / ⇧Z |
| Sections: Studio / Stems / Restore / Master / Library / Export | ⌘⌥1 / ⌘⌥2 / ⌘⌥3 / ⌘⌥4 / ⌘⌥5 / ⌘⌥6 |
| Toggle browser / clip detail / mixer / overview | ⌘⌥B / ⌘⌥L / Tab or ⌘⌥M / ⌘⌥O |
| Follow playhead / metronome | ⌘⇧F / ⌘⇧M |
| Taller / shorter waveforms, reset | ⌘⌥= / ⌘⌥- / ⌘⌥0 (or ⌘⌥+scroll) |
| Track height | Drag a track's bottom edge or ⌥+scroll over it (double-click the edge to reset); ⌘⌥H fits the tracks into the view |
| Solo only this track | ⌘-click its S button |

Clicking in a clip's body or the empty lane places the insert marker; dragging there selects time.
Drag a clip by its title bar to move it, also onto another track (hold ⌥ to copy it instead), or drag its edges
to trim. Time edits (delete/duplicate/insert time) apply to every track; split (⌘E) applies to the selected
tracks, and a clip's own Split menu item to its track only. Click a track header to select the
track (paste goes there), drag headers to reorder tracks, double-click the name to rename. Cuts get 3 ms fades so they don't click.

## Building

Requirements: CMake 3.22+, a C++20 compiler (Xcode or Command Line Tools on macOS, MSVC 2022 on Windows,
GCC/Clang on Linux), and Ninja (optional, recommended).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build              # run unit tests
open "build/GEditStudio_artefacts/Debug/GEdit Studio.app"   # macOS
```

JUCE is fetched automatically (tag set by `GEDIT_JUCE_TAG`). To use a local JUCE checkout instead:

```sh
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
```

To generate an Xcode project: `cmake -S . -B build-xcode -G Xcode`.

Debug builds can open a file and save a screenshot of the window, which is handy for checking UI changes:

```sh
GEDIT_SNAPSHOT=/tmp/shot.png "build/GEditStudio_artefacts/Debug/GEdit Studio.app/Contents/MacOS/GEdit Studio" track.wav
```

## Layout

The code is split into layers. Each layer is a folder, a CMake target and a namespace, and only uses the layers
listed before it:

```
Source/
  Core/     gedit::core    background jobs, concurrency (LockFreePublisher), time formatting
  Model/    gedit::model   Edit (undoable arrangement), Track, Clip, Source, BeatGrid, EditorState
  DSP/      gedit::dsp     effect framework, effects, DSP primitives, tempo/beat/key analysis
  IO/       gedit::io      decoding, export, project files, crash recovery, atomic writes, settings
  Engine/   gedit::engine  AudioEngine (device, transport, preview), ArrangementRenderer, offline render, jobs
  UI/       gedit::ui      Theme, LookAndFeel, ControlBar, Arrangement/, Browser/, Detail/, Widgets/
  App/      gedit::app     entry point, main window, commands and menus
Tests/<Layer>/             JUCE UnitTest suites, one file per class
tools/                     check_sources.py (standards check, runs in ctest), new_source.py (file scaffolding)
```

See [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md) for the rules on where code goes, effects, file I/O,
threading and style.

## Roadmap

[ROADMAP.md](ROADMAP.md) covers the vision, the releases, the engineering requirements and the technology choices.
The work is tracked as [milestones](https://github.com/JamesFNGibbons/GEdit-Studio/milestones), one epic issue per
system (label [`epic`](https://github.com/JamesFNGibbons/GEdit-Studio/labels/epic)) and the
[project board](https://github.com/users/JamesFNGibbons/projects/3). Issues labelled
[`good first issue`](https://github.com/JamesFNGibbons/GEdit-Studio/labels/good%20first%20issue) are a good place to start.

## Contributing

Contributions are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) to get started, and
[GOVERNANCE.md](GOVERNANCE.md) for how decisions are made. Everyone taking part follows the
[Code of Conduct](CODE_OF_CONDUCT.md). Report security issues privately as described in [SECURITY.md](SECURITY.md).

## Licence

Copyright (C) 2026 James Gibbons.

GEdit Studio is free software: you can redistribute it and/or modify it under the terms of the
**GNU General Public License v3.0 or later** (see [LICENSE](LICENSE)).

GEdit Studio is built on [JUCE](https://juce.com), which it uses under JUCE's AGPLv3 open-source licence.
Section 13 of the GPLv3 permits combining GPLv3 code with AGPLv3 code, so binaries you distribute are also subject
to the AGPLv3 terms for the JUCE parts.
