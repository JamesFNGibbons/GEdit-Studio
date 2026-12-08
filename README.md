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

GEdit Studio is a **developer preview** for macOS 14+ on Apple Silicon. **v1.0 Foundation** is nearly done,
**v1.1 Tempo & Key** is under way, and the first version of **v1.2 Stems** has landed: you can split a track into
six stems and edit them on the arrangement. [ROADMAP.md](ROADMAP.md) has the full plan, and the
[project board](https://github.com/users/JamesFNGibbons/projects/3) shows what's being worked on.

What works today:

- **Arrangement editing** in the style of Ableton's arrangement view, with multiple tracks:
  - a beat grid with quantise and snapping
  - split, cut/copy/paste, duplicate, delete and insert time
  - trims, clip gain and colour, fades and crossfades (linear or equal power), a loop region
  - full undo/redo
- **Stem separation (v1.2, first version)**: the Stems section (⌘⌥2) splits the selected track into
  **vocals, drums, bass, guitar, piano and other**, or vocals and instrumental. The stems land on new tracks below
  the original, lined up to the sample, as one undoable step.
  - **Ultra** (the default) runs BS-RoFormer-SW, then replaces its vocals with an ensemble of the anvuew BS-RoFormer
    and Kim Mel-Band RoFormer vocal models. **Fast** runs BS-RoFormer-SW alone. The stems always add back to the
    exact original.
  - Runs on the Apple Neural Engine and GPU through ONNX Runtime and CoreML, falling back to the CPU. Separation
    streams through the track and writes the stems to disk as it goes, so memory stays low even for long tracks.
    Results are cached, so separating the same file again is instant.
  - Models are **downloaded on demand** by a setup wizard (resumable, every file checked against its SHA-256), and
    **Settings > Models** shows the disk space they use and lets you delete them.
- **Analysis**:
  - automatic tempo, downbeat and key detection, running in the background
  - the key is stored with the track and shown as a Camelot chip (e.g. "Eb maj · 5B")
  - results are cached, so opening a file again doesn't analyse it again
- **Projects and export**:
  - project files (`.gedit`) that find their audio again after a move, plus autosave and crash recovery
  - audio export to WAV, AIFF, FLAC or MP3 (CBR/VBR, ID3 tags), for the whole arrangement, the loop or a selection
- **Browser and engine**:
  - a browser with places, search and preview
  - background decoding of dropped files, and a waveform overview that fills in while the mix renders
  - a playback engine with sample-accurate looping, anti-click fades and a metronome
  - a settings window (General, Audio, Models)

Not done yet: time stretching and pitch shifting (v1.1); per-stem waveform preview with solo and mute in the Stems
panel, and stem quality badges and vocal-section markers (the analysis code is in, the UI isn't); stem export and
batch separation; the Restore, Master and Library sections.

### Release plan

| Release | Focus |
|---|---|
| **v1.0 Foundation** (nearly done) | Multitrack arrangement, mixer, editing, project files, export, background jobs |
| **v1.1 Tempo & Key** (in progress) | Beat and key analysis and caching (done), time stretching and pitch shifting |
| **v1.2 Stems** (first version in) | AI stem separation (vocals, drums, bass, guitar, piano, other), stem analysis, export |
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

To split a track into stems, select it and open **Stems** (⌘⌥2). The first time, a short setup wizard downloads
the models. Pick Ultra or Fast, tick the stems you want and press **Separate**: the stems appear as new tracks under
the original, ready to edit. ⌘Z removes them again. Manage the downloaded models in **Settings > Models**.

The sections (⌘⌥1 to ⌘⌥6) are Studio, Stems, Restore, Master, Library and Export. Studio and Stems are built so far.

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
  DSP/      gedit::dsp     effects, DSP primitives, STFT, resampling, tempo/beat/key and stem analysis
  IO/       gedit::io      decoding, streaming audio I/O, export, project files, caches, downloads, model store
  AI/       gedit::ai      ONNX Runtime sessions (CoreML/CPU), chunked inference, stem separators and pipeline
  Engine/   gedit::engine  AudioEngine (device, transport, preview), ArrangementRenderer, offline render, jobs
  UI/       gedit::ui      Theme, LookAndFeel, ControlBar, Arrangement/, Browser/, Detail/, Stems/, Settings/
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
