# GEdit Studio roadmap

GEdit Studio is becoming a native C++ workstation that combines the best of an arrangement DAW, DJ editing software
and a restoration suite, with AI stem separation, restoration and mastering. It is not a full DAW. It is the best tool
for making **DJ edits, extended mixes, mashups and remixes**, and for **restoring older music**.

The work is tracked on GitHub:

- **[Project board](https://github.com/users/JamesFNGibbons/projects/3)**: every issue, by status.
- **[Milestones](https://github.com/JamesFNGibbons/GEdit-Studio/milestones)**: one per release below.
- **Epics**: one issue per system, listing its sub-issues (label [`epic`](https://github.com/JamesFNGibbons/GEdit-Studio/labels/epic)).

## Three pillars

| Create | Restore | Master |
|---|---|---|
| Edits, extended mixes, mashups, stems and remixes | Repair vinyl, tape, old MP3s and damaged recordings | Professional tone and loudness, without forcing one loudness on everything |

Restoration is a first-class feature, not an afterthought. Plenty of DAWs can arrange audio; one workflow that can
restore an old record, separate it into stems, build a DJ edit and master the result is what makes GEdit different.

## Releases

Systems are built in order rather than all at once.

| Release | Focus | Epics |
|---|---|---|
| **v1.0 Foundation** | Multitrack arrangement, playback, editing, project files, export, background jobs | [#1](https://github.com/JamesFNGibbons/GEdit-Studio/issues/1) Arrangement, [#9](https://github.com/JamesFNGibbons/GEdit-Studio/issues/9) Export, [#12](https://github.com/JamesFNGibbons/GEdit-Studio/issues/12) Release |
| **v1.1 Tempo & Key** | BPM, beat grid, downbeat and key detection; Rubber Band time stretching and pitch shifting | [#7](https://github.com/JamesFNGibbons/GEdit-Studio/issues/7) Music intelligence |
| **v1.2 Stems** | ONNX Runtime, model manager, BS-RoFormer and HTDemucs separation | [#11](https://github.com/JamesFNGibbons/GEdit-Studio/issues/11) AI platform, [#3](https://github.com/JamesFNGibbons/GEdit-Studio/issues/3) Stems |
| **v1.3 Restore** | Assessment, de-click, de-crackle, de-hiss, de-hum, de-clip, restoration modes, A/B | [#4](https://github.com/JamesFNGibbons/GEdit-Studio/issues/4) Restoration |
| **v1.4 Master** | Loudness metering, EQ, dynamics, limiter, mastering assistant and styles | [#5](https://github.com/JamesFNGibbons/GEdit-Studio/issues/5) Mastering |
| **v2.0 DJ Production** | Extended intros and outros, loop extension, transitions, mashups, cue export | [#2](https://github.com/JamesFNGibbons/GEdit-Studio/issues/2) DJ tools |
| **v2.1 Effects & Plugins** | Creative effects, device chains, automation lanes, VST3, MIDI | [#6](https://github.com/JamesFNGibbons/GEdit-Studio/issues/6) Effects, [#10](https://github.com/JamesFNGibbons/GEdit-Studio/issues/10) Plugins |
| **v3.0 Library** | Library database, metadata, duplicates, quality checks, similarity, batch processing | [#8](https://github.com/JamesFNGibbons/GEdit-Studio/issues/8) Library |

### Already in place

- C++20, CMake and JUCE 9; layered architecture, coding standards, CI on macOS and Linux, GPL licensing.
- Ableton-style arrangement: beat grid, quantise and snapping, split, cut/copy/paste, duplicate, delete/insert time,
  trims, clip gain, loop region, undo/redo, follow, zoom, resizable waveforms.
- Multitrack model and project format v2 (tracks, per-track volume, pan, mute and solo), a multitrack
  arrangement (stacked, resizable, reorderable tracks; drop files to add tracks; move and copy clips between
  tracks) with track headers, and a mixer view with channel strips and meters
  ([#97](https://github.com/JamesFNGibbons/GEdit-Studio/issues/97)). Mixing several tracks in the engine and an
  adjustable master volume are in progress ([#13](https://github.com/JamesFNGibbons/GEdit-Studio/issues/13),
  [#14](https://github.com/JamesFNGibbons/GEdit-Studio/issues/14)).
- `.gedit` project files with relinking, autosave and crash recovery.
- Background job queue; automatic BPM, downbeat and key detection on load.
- Offline rendering and an export dialog (WAV, AIFF, FLAC; whole arrangement, loop or selection).
- Playback engine with lock-free arrangement snapshots, sample-accurate loop, anti-click fades, metronome.
- File browser with places, search and preview.
- Frameworks: `dsp` effects (parameters, smoothing, chains, registry, gain), `io` (decoding, atomic writes, export,
  settings, projects).

## Main sections

The interface gains top-level sections; the arrangement stays one click away from all of them.

| Section | Purpose |
|---|---|
| Studio | Arrangement and editing |
| Stems | AI separation |
| Restore | Restoration |
| Master | AI mastering |
| Library | Music collection |
| Export | Rendering and batch export |

## Engineering requirements

These come on top of [the coding standards](docs/CODING_STANDARDS.md) and apply to every feature:

- Never run AI inference, analysis or file I/O on the real-time audio thread; heavy work runs as background jobs.
- Preallocated buffers, no allocation or locks in the audio callback; 32-bit float throughout.
- Non-destructive editing: the original audio is never modified, and processing history is kept and reversible.
- Offline rendering may use higher-quality settings than real-time playback, and processing is deterministic where possible.
- Sample-accurate clip positions; exports never clip or resample unexpectedly.
- No feature depends on one AI model: models are swappable through the model manager and benchmarked.
- Test against real vinyl, tape, MP3, CD and lossless recordings (the audio-quality test corpus).

## Technology choices

| Need | Choice | Notes |
|---|---|---|
| App, GUI, audio engine | JUCE 9 | In place. AGPLv3 combined with our GPLv3. |
| Tests | JUCE `UnitTest` | In place; one framework rather than adding Catch2. |
| Audio file I/O | JUCE formats | Covers WAV, AIFF, FLAC, OGG and MP3 decoding. libsndfile only if a format needs it. |
| FFT | `juce::dsp::FFT` | PFFFT if profiling shows FFT is a bottleneck. |
| Analysis | Custom DSP | aubio (GPL) stays an option if accuracy needs it. |
| Time stretch, pitch shift | Rubber Band | GPL, compatible with our licence. |
| AI inference | ONNX Runtime | MIT. CoreML, DirectML and CUDA execution providers. |
| Separation models | BS-RoFormer, HTDemucs, Mel-Band RoFormer | Weight licences are reviewed before shipping. |
| Library database | SQLite | Public domain. |
| Projects | JSON + referenced audio | Versioned, with migrations. |
| Plugins | VST3 SDK | Licence checked in the licensing audit. |

Every dependency and model is checked in the licensing audit before release.

## Proposing changes

Open an issue (feature request template) for new ideas. Big changes to scope or architecture follow
[GOVERNANCE.md](GOVERNANCE.md).
