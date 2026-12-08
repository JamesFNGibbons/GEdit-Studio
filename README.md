# GEdit Studio

An open-source workstation for **DJ edits, extended mixes, mashups and remixes**, and for **restoring older music**.
It combines an Ableton-style arrangement view and DJ editing tools with AI stem separation, a restoration suite and
mastering. It is not a full DAW: it aims to be the best tool for those jobs.

Built in C++20 with [JUCE](https://juce.com). Licensed GPL-3.0-or-later.

| Create | Restore | Master |
|---|---|---|
| Edits, extended mixes, mashups, stems and remixes | Repair vinyl, tape, old MP3s and damaged recordings | Professional tone and loudness, without forcing one loudness on everything |

![GEdit Studio: the arrangement with the overview, a track and the Restore view underneath](docs/screenshots/studio.png)

| Master | Devices |
|---|---|
| ![The Master section: calibrated waveform, loudness meters and the Mastering Assistant with its knobs and EQ](docs/screenshots/master.png) | ![The device view: the effects browser and a track's device chain](docs/screenshots/devices.png) |
| **Stems** | **Mixer** |
| ![The Stems section: choose a quality and the stems to split out](docs/screenshots/stems.png) | ![The mixer under the arrangement](docs/screenshots/mixer.png) |

The screenshots use a synthesised demo track. Regenerate them from a Debug build with `tools/screenshots.sh`.

Restore an old record, split it into stems, build the edit and master it, all in one workflow.

## Status

GEdit Studio is a **developer preview** for macOS 14+ on Apple Silicon. **v1.2 Stems**, **v1.3 Restore** and
**v1.4 Master** are in, apart from the items listed under "Not done yet" below. **v1.0 Foundation** is done apart
from the licensing audit and installers, and **v1.1 Tempo & Key** is in: tempo and key analysis, time stretching, pitch
shifting and warp markers.
[ROADMAP.md](ROADMAP.md) has the full plan, and the [project board](https://github.com/users/JamesFNGibbons/projects/3)
shows what's being worked on.

What works today:

- **Arrangement editing** in the style of Ableton's arrangement view, with multiple tracks:
  - a beat grid with quantise and snapping
  - split, cut/copy/paste, duplicate, delete and insert time
  - trims, clip gain and colour, fades and crossfades (linear or equal power), a loop region
  - a mixer with volume, pan, mute and solo, and full undo/redo
- **Warp and pitch (v1.1)**: per-clip **Warp** keeps clips in time when the project tempo changes (Rubber Band, its
  finest engine for export); **transpose** ±24 semitones and ±50 cents with formant preservation, showing the new key and
  Camelot code; **warp markers**, placed by **Auto-Warp** from the real beats or by hand, lock a drifting live or vinyl
  recording to the grid. See [Warp and pitch](docs/guide/warp-and-pitch.md).
- **Stems (v1.2)**: split a track into **vocals, drums, bass and other**, plus **guitar and piano** at Ultra, or
  vocals and instrumental. Use the Stems section (⌘⌥2) or right-click a clip or track > **Separate Stems…**.
  - Three qualities: **Fast** (HT Demucs), **Balanced** (SCNet XL) and **Ultra**, the default (BS-RoFormer SW for
    the instruments plus an ensemble of two RoFormer vocal models).
  - The stems land on new tracks under the original, with copies of its clips lined up to the sample, as one undoable
    step. Separating the same file again is instant, because results are cached.
  - Stem waveforms fill in while it separates, and you can play each one as it goes.
  - Runs on the Apple Silicon GPU (WebGPU or Core ML) when an on-device check passes, otherwise on the CPU.
    Separation streams to disk and checks for free memory, so long tracks stay light.
  - Models are **downloaded on demand** by a setup wizard (resumable, every file checked against its SHA-256), and
    **Settings > Models** manages them.
- **Restore (v1.3)**: the **Restore** tab under the arrangement analyses a track (a score out of 100, findings in
  plain English and markers on the clips), then repairs it with **de-click, de-crackle, de-hiss, de-hum and
  de-clip**.
  - Modes: Auto, Vinyl, Tape, Old MP3, CD / Digital, Gentle and Custom.
  - A level-matched A/B preview of Original, Restored and the Difference.
  - **Restore Track** renders a restored copy; the original is kept, and **Use Original** / **Use Restored** switch
    between them. The Restore section (⌘⌥3) shows every track at a glance, with Analyse All and Restore All.
- **Devices and mastering (v1.4)**:
  - device chains on every track and the master, in a bottom device view (⇧Tab) with a browser to drag devices
    from
  - devices: an 8-band EQ with Mid/Side, a compressor (side-chain high-pass, lookahead), a 3-band multiband
    compressor, stereo width with bass mono, saturation, a true-peak limiter and gain
  - a loudness meter (integrated, short-term and momentary LUFS, true peak and LRA) that resets when you play from
    stop
  - the **Master** section (⌘⌥4): a Mastering Assistant with six styles (Club, Streaming, Loud & Punchy, Warm Vinyl,
    Transparent, Preserve Dynamics), loudness and true-peak targets, **Analyse & Suggest** and **Apply to Master**
  - a level-matched Original/Mastered A/B
  - a calibrated master waveform (fixed dBFS scale and ruler, Original, Mastered or Overlay, a gain-reduction lane, a
    "Heavily limited" warning, colour by frequency, zoom and scroll) that renders in the background
  - knobs for each master device, and an EQ editor over a live pre/post spectrum
- **Analysis**:
  - automatic tempo, downbeat and key detection, running in the background
  - the key is stored with the track and shown as a Camelot chip (e.g. "Eb maj · 5B")
  - results are cached, so opening a file again doesn't analyse it again
- **Projects and export**:
  - project files (`.gedit`) that find their audio again after a move, plus autosave and crash recovery
  - audio export to WAV, AIFF, FLAC or MP3 (CBR/VBR, ID3 tags), for the whole arrangement, the loop or a selection,
    with peak or **loudness normalisation** (a LUFS target and a true-peak ceiling)
- **Browser and engine**:
  - a browser with places, search and preview
  - background decoding of dropped files, and an overview of the mix that fills in while it renders
  - a playback engine with sample-accurate looping, anti-click fades and a metronome
  - a settings window (General, Audio, Models)

Not done yet:

- **v1.2**: stem export and batch separation ([#44](https://github.com/JamesFNGibbons/GEdit-Studio/issues/44)); the
  model licensing review is still open ([#38](https://github.com/JamesFNGibbons/GEdit-Studio/issues/38)).
- **v1.3**: spectral repair ([#53](https://github.com/JamesFNGibbons/GEdit-Studio/issues/53)), stereo restoration
  ([#54](https://github.com/JamesFNGibbons/GEdit-Studio/issues/54)) and AI restoration models
  ([#55](https://github.com/JamesFNGibbons/GEdit-Studio/issues/55)).
- **v1.4**: no delay compensation during playback (exports compensate for the master chain, but not yet for track
  chains); devices can be dropped on track headers but not yet on lanes
  ([#79](https://github.com/JamesFNGibbons/GEdit-Studio/issues/79)).
- The Library and Export sections; installers and the licensing audit.

### Release plan

| Release | Focus |
|---|---|
| **v1.0 Foundation** (done; licensing audit and installers to come) | Multitrack arrangement, mixer, editing, project files, export, background jobs |
| **v1.1 Tempo & Key** (done apart from finishing key detection) | Beat and key analysis and caching, time stretching, pitch shifting and warp markers |
| **v1.2 Stems** (done, apart from stem export and batch) | AI stem separation (vocals, drums, bass, other, guitar, piano), model manager, GPU acceleration |
| **v1.3 Restore** (done, apart from spectral, stereo and AI repair) | Assessment, de-click, de-crackle, de-hiss, de-hum, de-clip, restoration modes, A/B |
| **v1.4 Master** (done) | Loudness metering, EQ, dynamics, limiter, mastering assistant, loudness-normalised export |
| **v2.0 DJ Production** | Extended intros and outros, loop extension, transitions, mashups, cue export |
| **v2.1 Effects & Plugins** | Creative effects, device chains on lanes, automation, VST3, MIDI |
| **v3.0 Library** | Music library, metadata, duplicates, quality checks, batch processing |

## Using it

The layout follows Ableton Live's arrangement view: a control bar on top, the browser on the left, the arrangement in
the middle and the clip detail, devices or mixer underneath. A first edit goes like this:

1. Drop a track onto the arrangement (or double-click it in the browser). Esc cancels a load.
2. The BPM, bar 1 and key are detected automatically. If the detection is off, fix the BPM and drag the 1.1.1
   marker onto the first downbeat.
3. Chop on the grid with **Quantise** on, rearrange, add fades and crossfades, and set a loop.
4. Export to WAV, AIFF, FLAC or MP3 with ⌘⇧R, and save the project with ⌘S.

Then, as you need them:

- **Stems**: right-click the track > **Separate Stems…**, or open **Stems** (⌘⌥2), pick a quality, tick the stems
  and press **Separate**. The first time, a short setup wizard downloads the models. ⌘Z removes the stems again.
- **Restore**: open the **Restore** tab under the arrangement, check the score and findings, pick a mode, compare
  with **Preview**, then **Restore Track**.
- **Master**: open **Master** (⌘⌥4), pick a style, press **Analyse & Suggest** and then **Apply to Master**.
  Compare with **Original** / **Mastered**, and fine-tune in the device view (⇧Tab).

The sections (⌘⌥1 to ⌘⌥6) are Studio, Stems, Restore, Master, Library and Export. Library and Export are still to
come.

The **[user guide](docs/guide/README.md)** has a step-by-step first edit, the editing tools, tempo and grid, stems,
restoration, devices, mastering, export, projects and autosave, and the
[full list of keyboard shortcuts](docs/guide/shortcuts.md).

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
  Core/     gedit::core    background jobs, concurrency (LockFreePublisher), memory guard, time formatting
  Model/    gedit::model   Edit (undoable arrangement), Track, Clip, Source, BeatGrid, EditorState, device chains
  DSP/      gedit::dsp     effects, mastering devices and loudness, restoration, STFT, resampling, analysis
  IO/       gedit::io      decoding, streaming audio I/O, export, project files, caches, downloads, model store
  AI/       gedit::ai      ONNX Runtime sessions (WebGPU/CoreML/CPU), chunked inference, stem separators, pipeline
  Engine/   gedit::engine  AudioEngine, ArrangementRenderer, device chains, master bus, offline render, jobs
  UI/       gedit::ui      Theme, ControlBar, Arrangement/, Browser/, Detail/, Devices/, Master/, Restore/, Stems/, ...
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
