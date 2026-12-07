# GEdit Studio

An open-source, Ableton-inspired editor for making quick DJ edits. Load a track, set its beat grid,
chop it on the grid, and rearrange or cut sections to make shorter, mix-ready versions.

Built with C++20 and [JUCE](https://juce.com).

## Status

Early but usable. The layout follows Ableton Live's arrangement workflow:

- **Control bar**: tap tempo, tempo field (drag or type), ÷2/×2, metronome, quantise + grid size, bars.beats.16ths
  position, play/stop/loop, loop start/length, follow, CPU and output meter
- **Browser** (left): places, folder tree, search (⌘F), drag files onto the arrangement or double-click
  to load. Turn on the headphones toggle to preview files when you select them (Space or Esc stops a preview)
- **Arrangement**: bar ruler with loop brace, coloured clips with waveforms, track header, min:sec ruler
- **Clip detail** (bottom): clip name, colour and gain; sample BPM, region, "Set 1.1.1" and nudge;
  a zoomable sample editor with draggable region handles and a 1.1.1 grid marker
- **Status bar**: explains whatever control is under the mouse

### Workflow

1. Drop a track on the arrangement (or double-click it in the browser).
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
| Delete clips / clear selected time | Delete |
| Delete time (close the gap) | ⌘⇧Delete |
| Insert silence | ⌘I |
| Loop selection / toggle loop | ⌘L / ⌘⇧L |
| Select all / deselect | ⌘A / Esc |
| Quantise on/off | ⌘4 |
| Undo / redo | ⌘Z / ⌘⇧Z |
| Zoom in / out / fit | = / - / ⇧Z |
| Toggle browser / clip detail | ⌘⌥B / ⌘⌥L |
| Follow playhead / metronome | ⌘⇧F / ⌘⇧M |
| Taller / shorter waveforms, reset | ⌘⌥= / ⌘⌥- / ⌘⌥0 (or ⌘⌥+scroll) |
| Track height | Drag the track's bottom edge or ⌥+scroll; ⌘⌥H (or double-click the edge) fills the view |

Clicking in a clip's body or the empty lane places the insert marker; dragging there selects time.
Drag a clip by its title bar to move it (hold ⌥ to copy it instead), or drag its edges to trim. Cuts get 3 ms fades so they don't click.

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
  Core/     gedit::core    concurrency (LockFreePublisher), formatting, small utilities
  Model/    gedit::model   Edit (undoable arrangement), Clip, BeatGrid, EditorState
  DSP/      gedit::dsp     effect framework, effects and DSP primitives
  IO/       gedit::io      decoding, writing/export, atomic file writes, app settings
  Engine/   gedit::engine  AudioEngine (device, transport, preview) and ArrangementRenderer
  UI/       gedit::ui      Theme, LookAndFeel, ControlBar, Arrangement/, Browser/, Detail/, Widgets/
  App/      gedit::app     entry point, main window, commands and menus
Tests/<Layer>/             JUCE UnitTest suites, one file per class
tools/                     check_sources.py (standards check, runs in ctest), new_source.py (file scaffolding)
```

See [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md) for the rules on where code goes, effects, file I/O,
threading and style.

## Roadmap

See [ROADMAP.md](ROADMAP.md) and the [project board](https://github.com/users/JamesFNGibbons/projects/3).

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
