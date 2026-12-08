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
| **v1.0 Foundation** (done, apart from release work) | Multitrack arrangement, playback, editing, project files, export, background jobs | [#1](https://github.com/JamesFNGibbons/GEdit-Studio/issues/1) Arrangement, [#9](https://github.com/JamesFNGibbons/GEdit-Studio/issues/9) Export, [#12](https://github.com/JamesFNGibbons/GEdit-Studio/issues/12) Release |
| **v1.1 Tempo & Key** (done apart from #30) | BPM, beat grid, downbeat and key detection; Rubber Band time stretching and pitch shifting | [#7](https://github.com/JamesFNGibbons/GEdit-Studio/issues/7) Music intelligence |
| **v1.2 Stems** (done, apart from stem export) | ONNX Runtime, model manager, BS-RoFormer, SCNet and HT Demucs separation | [#11](https://github.com/JamesFNGibbons/GEdit-Studio/issues/11) AI platform, [#3](https://github.com/JamesFNGibbons/GEdit-Studio/issues/3) Stems |
| **v1.3 Restore** (done, apart from spectral, stereo and AI repair) | Assessment, de-click, de-crackle, de-hiss, de-hum, de-clip, restoration modes, A/B | [#4](https://github.com/JamesFNGibbons/GEdit-Studio/issues/4) Restoration |
| **v1.4 Master** (done) | Loudness metering, EQ, dynamics, limiter, mastering assistant and styles, device chains | [#5](https://github.com/JamesFNGibbons/GEdit-Studio/issues/5) Mastering |
| **v2.0 DJ Production** | Extended intros and outros, loop extension, transitions, mashups, cue export | [#2](https://github.com/JamesFNGibbons/GEdit-Studio/issues/2) DJ tools |
| **v2.1 Effects & Plugins** | Creative effects, device chains, automation lanes, VST3, MIDI | [#6](https://github.com/JamesFNGibbons/GEdit-Studio/issues/6) Effects, [#10](https://github.com/JamesFNGibbons/GEdit-Studio/issues/10) Plugins |
| **v3.0 Library** | Library database, metadata, duplicates, quality checks, similarity, batch processing | [#8](https://github.com/JamesFNGibbons/GEdit-Studio/issues/8) Library |

### Progress

Status as of December 2026, following the closed issues on GitHub. "Done" means the issue is closed and the feature
is on `main`.

**Foundations in place:** C++20, CMake and JUCE 9; a layered architecture (core, model, dsp, io, ai, engine, ui,
app), coding standards, CI on macOS and Linux, GPL licensing.

#### v1.0 Foundation: done, apart from release work

- Done: multitrack model and arrangement ([#13](https://github.com/JamesFNGibbons/GEdit-Studio/issues/13)), track
  mixer and mixer view ([#14](https://github.com/JamesFNGibbons/GEdit-Studio/issues/14),
  [#97](https://github.com/JamesFNGibbons/GEdit-Studio/issues/97)), drag and drop
  ([#15](https://github.com/JamesFNGibbons/GEdit-Studio/issues/15)), cut, copy and paste
  ([#16](https://github.com/JamesFNGibbons/GEdit-Studio/issues/16)), fades and crossfades
  ([#17](https://github.com/JamesFNGibbons/GEdit-Studio/issues/17)), `.gedit` projects, autosave and crash recovery
  ([#18](https://github.com/JamesFNGibbons/GEdit-Studio/issues/18),
  [#19](https://github.com/JamesFNGibbons/GEdit-Studio/issues/19)), offline render and the export dialog with MP3
  ([#20](https://github.com/JamesFNGibbons/GEdit-Studio/issues/20)–[#22](https://github.com/JamesFNGibbons/GEdit-Studio/issues/22)),
  section navigation ([#23](https://github.com/JamesFNGibbons/GEdit-Studio/issues/23)), background jobs
  ([#24](https://github.com/JamesFNGibbons/GEdit-Studio/issues/24)), the peak cache
  ([#25](https://github.com/JamesFNGibbons/GEdit-Studio/issues/25)), portable builds
  ([#26](https://github.com/JamesFNGibbons/GEdit-Studio/issues/26)), the user guide
  ([#94](https://github.com/JamesFNGibbons/GEdit-Studio/issues/94)), performance budgets
  ([#95](https://github.com/JamesFNGibbons/GEdit-Studio/issues/95)), Alt-drag copy
  ([#96](https://github.com/JamesFNGibbons/GEdit-Studio/issues/96)) and the settings window
  ([#101](https://github.com/JamesFNGibbons/GEdit-Studio/issues/101)).
- Open: the licensing audit and third-party notices ([#27](https://github.com/JamesFNGibbons/GEdit-Studio/issues/27));
  installers, signing and notarisation ([#93](https://github.com/JamesFNGibbons/GEdit-Studio/issues/93), deferred
  while this is a developer preview).

#### v1.1 Tempo & Key: done, apart from finishing key detection

- Done: BPM detection ([#28](https://github.com/JamesFNGibbons/GEdit-Studio/issues/28)), beat and downbeat detection
  ([#29](https://github.com/JamesFNGibbons/GEdit-Studio/issues/29)), the analysis cache
  ([#31](https://github.com/JamesFNGibbons/GEdit-Studio/issues/31)), clip timing groundwork
  ([#100](https://github.com/JamesFNGibbons/GEdit-Studio/issues/100)).
- Partial: key detection ([#30](https://github.com/JamesFNGibbons/GEdit-Studio/issues/30)); the key is detected,
  stored and shown as a Camelot chip.
- Done: time stretching with Rubber Band ([#32](https://github.com/JamesFNGibbons/GEdit-Studio/issues/32)), pitch and
  key shifting ([#33](https://github.com/JamesFNGibbons/GEdit-Studio/issues/33)), warp markers with Auto-Warp
  ([#34](https://github.com/JamesFNGibbons/GEdit-Studio/issues/34)).

#### v1.2 Stems: done, apart from stem export and batch

- Done: ONNX Runtime with GPU providers ([#35](https://github.com/JamesFNGibbons/GEdit-Studio/issues/35)), the model
  manager with on-demand downloads, a setup wizard and Settings > Models
  ([#36](https://github.com/JamesFNGibbons/GEdit-Studio/issues/36)), chunked inference
  ([#37](https://github.com/JamesFNGibbons/GEdit-Studio/issues/37)), BS-RoFormer, HT Demucs and Mel-Band RoFormer
  separation ([#39](https://github.com/JamesFNGibbons/GEdit-Studio/issues/39)–[#41](https://github.com/JamesFNGibbons/GEdit-Studio/issues/41)),
  the Stems panel ([#42](https://github.com/JamesFNGibbons/GEdit-Studio/issues/42)), importing stems into the
  arrangement ([#43](https://github.com/JamesFNGibbons/GEdit-Studio/issues/43)), and streaming separation within a
  memory budget ([#102](https://github.com/JamesFNGibbons/GEdit-Studio/issues/102), still open for the rest of the
  app).
- What shipped: Fast (HT Demucs), Balanced (SCNet XL) and Ultra (BS-RoFormer SW plus an anvuew BS-RoFormer and Kim
  Mel-Band RoFormer vocal ensemble, the default); GPU acceleration on Apple Silicon (WebGPU or Core ML) with an
  on-device check and a CPU fallback; live stem previews while separating; right-click **Separate Stems…** on clips
  and tracks; a memory guard; a result cache.
- Open: stem export and batch separation ([#44](https://github.com/JamesFNGibbons/GEdit-Studio/issues/44)); the model
  licensing review ([#38](https://github.com/JamesFNGibbons/GEdit-Studio/issues/38)). Starting a separation at the
  playhead is in the engine but no current model supports it yet.

#### v1.3 Restore: done, apart from spectral, stereo and AI repair

- Done: quality assessment ([#45](https://github.com/JamesFNGibbons/GEdit-Studio/issues/45)), de-click, de-crackle,
  de-hiss, de-hum and de-clip ([#46](https://github.com/JamesFNGibbons/GEdit-Studio/issues/46)–[#50](https://github.com/JamesFNGibbons/GEdit-Studio/issues/50)),
  the pipeline and modes ([#51](https://github.com/JamesFNGibbons/GEdit-Studio/issues/51)), the Restore panel with
  A/B ([#52](https://github.com/JamesFNGibbons/GEdit-Studio/issues/52)), and original and restored versions
  ([#90](https://github.com/JamesFNGibbons/GEdit-Studio/issues/90), from v3.0).
- What shipped: a score and findings with markers on the clips; Auto, Vinyl, Tape, Old MP3, CD / Digital, Gentle and
  Custom modes; a level-matched Original / Restored / Difference preview; Restore Track; Use Original / Use Restored
  on clips and tracks; "Clip | Restore" tabs under the arrangement and the Restore section as an overview.
- Open: spectrogram view and spectral repair ([#53](https://github.com/JamesFNGibbons/GEdit-Studio/issues/53)),
  stereo restoration ([#54](https://github.com/JamesFNGibbons/GEdit-Studio/issues/54)), ML restoration models
  ([#55](https://github.com/JamesFNGibbons/GEdit-Studio/issues/55)), the audio-quality test corpus
  ([#56](https://github.com/JamesFNGibbons/GEdit-Studio/issues/56)).

#### v1.4 Master: done

- Done: the loudness meter ([#57](https://github.com/JamesFNGibbons/GEdit-Studio/issues/57)), parametric EQ
  ([#58](https://github.com/JamesFNGibbons/GEdit-Studio/issues/58)), compressor with side-chain
  ([#59](https://github.com/JamesFNGibbons/GEdit-Studio/issues/59)), multiband compressor
  ([#60](https://github.com/JamesFNGibbons/GEdit-Studio/issues/60)), true-peak limiter
  ([#61](https://github.com/JamesFNGibbons/GEdit-Studio/issues/61)), stereo width and saturation
  ([#62](https://github.com/JamesFNGibbons/GEdit-Studio/issues/62)), mastering analysis
  ([#63](https://github.com/JamesFNGibbons/GEdit-Studio/issues/63)), the assistant, styles and targets
  ([#64](https://github.com/JamesFNGibbons/GEdit-Studio/issues/64)), the Master panel with A/B
  ([#65](https://github.com/JamesFNGibbons/GEdit-Studio/issues/65)), loudness-normalised export
  ([#66](https://github.com/JamesFNGibbons/GEdit-Studio/issues/66)).
- What shipped: device chains on every track and the master in a bottom device view (⇧Tab) with a device browser
  (part of [#79](https://github.com/JamesFNGibbons/GEdit-Studio/issues/79)); six assistant styles (Club, Streaming,
  Loud & Punchy, Warm Vinyl, Transparent, Preserve Dynamics); a level-matched Original / Mastered A/B; a calibrated,
  streaming master waveform with a gain-reduction lane and a "Heavily limited" warning; mastering knobs and an EQ
  editor over a live pre/post spectrum.
- Known gaps: no delay compensation during playback (exports compensate for the master chain, not yet for track
  chains); devices can't be dropped onto arrangement lanes yet
  ([#79](https://github.com/JamesFNGibbons/GEdit-Studio/issues/79)).

#### v2.0 onwards

Not started. Per-track device chains ([#79](https://github.com/JamesFNGibbons/GEdit-Studio/issues/79)) are partly in
place from v1.4.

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
| AI inference | ONNX Runtime | In place. MIT. WebGPU and Core ML on Apple Silicon, with a CPU fallback. |
| Separation models | HT Demucs, SCNet XL, BS-RoFormer, Mel-Band RoFormer | In place, downloaded on demand (see [docs/MODELS.md](docs/MODELS.md)). Weight licences are reviewed before a public release. |
| Library database | SQLite | Public domain. |
| Projects | JSON + referenced audio | Versioned, with migrations. |
| Plugins | VST3 SDK | Licence checked in the licensing audit. |

Every dependency and model is checked in the licensing audit before release.

## Proposing changes

Open an issue (feature request template) for new ideas. Big changes to scope or architecture follow
[GOVERNANCE.md](GOVERNANCE.md).
