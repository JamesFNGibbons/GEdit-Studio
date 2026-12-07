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
- **Audio export** to WAV, AIFF, FLAC or MP3, for the whole arrangement, the loop or a selection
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

The layout follows Ableton Live's arrangement view: a control bar on top, the browser on the left, the arrangement in
the middle and the clip detail or mixer underneath. A first edit goes like this:

1. Drop a track onto the arrangement (or double-click it in the browser). Esc cancels a load.
2. The BPM, bar 1 and key are detected automatically. If the detection is off, fix the BPM and drag the 1.1.1
   marker onto the first downbeat.
3. Chop on the grid with **Quantise** on, rearrange, add fades and crossfades, and set a loop.
4. Export to WAV, AIFF, FLAC or MP3 with ⌘⇧R, and save the project with ⌘S.

The sections (⌘⌥1 to ⌘⌥6) are Studio, Stems, Restore, Master, Library and Export. Only Studio is built so far.

The **[user guide](docs/guide/README.md)** has a step-by-step first edit, the editing tools, tempo and grid,
export, projects and autosave, and the [full list of keyboard shortcuts](docs/guide/shortcuts.md).

## Building

Requirements: macOS 14 or later on Apple Silicon (the supported platform; the AI features use CoreML), CMake 3.22+,
Xcode or the Command Line Tools, and Ninja (optional, recommended). The code is kept portable and CI also builds on
Linux, but only macOS is supported for now.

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
