# GEdit Studio coding standards

These rules keep a fast-growing codebase consistent, modular and easy to reuse. `tools/check_sources.py` enforces the
mechanical ones and runs as the `SourceStandards` ctest test, so `ctest` fails when a rule is broken. Reviewers check the rest.

## 1. Licence header

Every file that can hold a comment starts with the GPL header. `.h`/`.cpp` files use the C-style form below. CMake,
Python and config files use the same text with `# ` line prefixes; scripts put it after the shebang line.

```cpp
/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
```

- **Author** lines list everyone who has worked on the file, one `Author:   Name` line each, in the order they
  first touched it.
  - The person who creates the file is the first author.
  - **When you change a file you're not yet listed in, add your own `Author:` line below the existing ones.**
  - Authors are **append-only**: never remove, replace or reorder an existing name, even if you rewrite their code.
  - Use your real or preferred name, the same one as your git `user.name`.
- **Created** is the date the file was first added. It never changes.
- **Modified** is the date of the last change. **Update it by hand whenever you edit a file.** It must be a valid
  date, not earlier than Created and not in the future.
- **Copyright** names the project owner. Contributors keep the copyright in their own changes and license them
  under GPL-3.0-or-later by signing off their commits (see [CONTRIBUTING.md](../CONTRIBUTING.md)).
- `tools/check_sources.py` enforces this. It compares each file with the base revision (`HEAD` locally, the PR
  base in CI) and fails if an author disappears or Created changes.
- Don't create files by hand. `tools/new_source.py Layer/Path/ClassName [--header-only] [--test]` writes the header
  with you as author (from `git config user.name`, or `--author`), today's date, the right namespace and a test stub.

A file two people have worked on:

```cpp
 * Author:   James Gibbons
 * Author:   Jane Doe
 * Created:  2026-12-07
 * Modified: 2027-02-14
```
- Exempt: Markdown, JSON, `LICENSE`, and binary or generated files.

The project is licensed **GPL-3.0-or-later** (see `LICENSE`). JUCE is used under its AGPLv3 open-source licence;
GPLv3 §13 allows combining the two, and distributed builds are subject to the AGPLv3 terms for the JUCE parts.

## 2. Architecture: layers

The code is split into layers. Each layer is one folder, one CMake target and one namespace, and may only depend on
the layers below it. Nothing reaches upward, so lower layers stay reusable and testable without the UI.

| Layer | Folder | Namespace | May use | What lives here |
|---|---|---|---|---|
| core | `Source/Core` | `gedit::core` | (none) | Generic building blocks: concurrency, formatting, small utilities. No audio or UI. |
| model | `Source/Model` | `gedit::model` | core | The document: `Edit`, clips, beat grid, undo, editor/session state. |
| dsp | `Source/DSP` | `gedit::dsp` | core | Real-time audio processing: the effect framework, effects and primitives. |
| io | `Source/IO` | `gedit::io` | core, model, dsp | All file and settings access: decoding, writing, export, project files, app settings, model files. |
| ai | `Source/AI` | `gedit::ai` | core, model, dsp, io | Neural-network inference (ONNX Runtime, CoreML with a CPU fallback) for stems and restoration. Worker threads only, never the audio thread. |
| engine | `Source/Engine` | `gedit::engine` | core, model, dsp, io, ai | Audio device, transport, rendering the arrangement, preview. |
| ui | `Source/UI` | `gedit::ui` | all of the above | Components, look-and-feel, theme. Presentation only. |
| app | `Source/App` | `gedit::app` | everything | Entry point, main window, commands, menus. Wiring, not logic. |

- **Sub-namespaces** follow sub-folders where useful, e.g. `gedit::ui::browser` and `gedit::dsp::effects`.
- **Using a lower layer** means qualifying its names (`model::Edit`). Forward-declare another layer's types in their
  own namespace: `namespace gedit::engine { class AudioEngine; }`.
- **Adding a layer or changing a dependency** is an architecture decision (see [GOVERNANCE.md](../GOVERNANCE.md)).
  Update `CMakeLists.txt`, `tools/check_sources.py` and this table together.
- **Where new code goes:** if it doesn't need the layer it's in, it belongs lower down. A helper written for a UI
  component that has nothing to do with the UI belongs in `core`.

## 3. Language, formatting and naming

- **Language:** C++20 and JUCE 9. Prefer the standard library and JUCE over new dependencies. A new third-party
  dependency needs maintainer approval.
- **Formatting:** `clang-format` with the repo's `.clang-format`. Run `clang-format -i` on changed files before
  committing. Editors pick up `.editorconfig`.
- **Warnings:** zero warnings under JUCE's recommended warning flags. Fix the cause. Where a warning is deliberately
  accepted (e.g. an exact float compare used for change detection), wrap just that line in
  `JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE` with a comment explaining why.
- **Names:**
  - types: `PascalCase`
  - functions, variables and members: `camelCase`
  - constants: `constexpr camelCase`
  - macros (rare): `GEDIT_UPPER_CASE`
  - no Hungarian notation and no `m_` prefixes
- **Files:**
  - one primary class per `.h`/`.cpp` pair, named after the class (`ClipLane.h` → `class ClipLane`)
  - tiny private helpers can share a file
  - headers use `#pragma once`
- **Includes:** in this order, each group separated by a blank line:
  1. the file's own header
  2. GEdit headers, by layer path (`"Model/Edit.h"`)
  3. JUCE modules (`<juce_core/juce_core.h>`)
  4. the standard library

  Include what you use. Forward-declare in headers when that's enough.
- **Comments:** `/** */` doc comments on every public class and function: say what it is for, who owns it and which
  thread may call it. Inside functions, comment *why*, not *what*.

## 4. Design rules

- **Ownership:**
  - `std::unique_ptr` for owned objects
  - references for required non-owned dependencies, passed in the constructor
  - `std::shared_ptr<const T>` only for immutable data shared across threads
  - no raw `new`/`delete` except where a JUCE API takes ownership (e.g. `setContentOwned`)
- **Dependencies come in, not out.** Components get what they need through their constructor. No globals or
  singletons beyond what JUCE requires.
- **One source of truth.** The model owns document state. All document changes go through `model::Edit`, so they're
  undoable and every view hears about them through `Edit::Listener`. UI-only state lives in `model::EditorState`.
- **Keep the UI thin.** Components turn input into model or engine calls and draw state. Anything you could unit
  test without a window belongs in a lower layer.
- **Errors:**
  - operations that can fail return `juce::Result` (or `std::optional` when "no value" is the only failure) with a
    message a user can understand
  - no exceptions across layer boundaries
  - `jassert` for programmer errors only
- **Reuse before writing.** Check `core`, `UI/Widgets`, `dsp/Primitives` and `io` first. If you copy code a second
  time, extract it instead.

## 5. Threading and real-time safety

- **Thread notes:** every public method's doc comment says where it may be called: *Message thread*, *Audio thread*
  or *Any thread*.
- **Audio-thread code must never:**
  - allocate or free memory
  - take a lock that can block
  - do file or network I/O
  - log
  - call into the UI

  Mark such functions `noexcept`.
- **Handing data to the audio thread:**
  - immutable snapshots through `core::LockFreePublisher<T>`
  - single values through `std::atomic`
  - objects are freed on the message thread
- **Background work** (decoding, analysis, rendering, exporting, AI inference) runs as a `core::Job` on the app's
  `core::JobQueue`, which reports progress and results on the message thread and supports cancellation. Use a
  dedicated `juce::Thread` only for long-lived services (e.g. the browser's file search).

## 6. Audio effects (`Source/DSP`)

Every effect follows the same shape so effects can be chained, saved, automated and shown in generic UIs:

- It implements `dsp::Effect`: `prepare`, `reset`, `process` (real-time safe, `noexcept`), latency and tail
  reporting, and a static `EffectDescriptor` (id, name, category, version).
- **Parameters:**
  - everything adjustable is a `dsp::Parameter` in the effect's `ParameterSet`, with a range, default and unit
  - parameters are smoothed on the audio thread
  - no other public setters for audio state
- **Registration:** the effect registers itself with `GEDIT_REGISTER_EFFECT` so `EffectRegistry` can create it by id.
  Ids are stable strings (`"gedit.gain"`) and never change once released, because saved projects refer to them.
- **State** is saved and loaded through `ParameterSet` ↔ `juce::ValueTree`. Bump the descriptor version when the
  meaning of saved state changes, and keep loading older versions.
- **Layout:**
  - `DSP/Framework/`: the framework itself
  - `DSP/Effects/<Category>/<Name>Effect.{h,cpp}`: one folder per category
  - `DSP/Primitives/`: stateless building blocks such as fades, gain laws and interpolation
- **Tests:** each effect gets tests in `Tests/DSP/` covering silence in → silence out, parameter smoothing (no
  zipper steps), bypass and save/load round-trip.

## 7. Files, export and settings (`Source/IO`)

- **All file access goes through `io`.** No other layer opens files or calls `juce::AudioFormatManager` directly to
  read or write.
- **Writes are atomic:** go through `io::AtomicFileWriter` (write to a temporary file next to the target, then
  rename), so a crash or a full disk never leaves a half-written file.
- **Audio:** decode with `io::AudioDecoder`; write with `io::AudioFileWriter` and `io::AudioExportSettings`
  (format, bit depth, sample rate).
- **Settings:** only through `io::AppSettings`, with dotted, namespaced keys (`browser.userPlaces`). Never create
  another `PropertiesFile`.
- **Project files** (when added) are versioned. Loading must accept every older version, so add migrations rather
  than breaking old files.
- **Tests:** round-trip every format a writer supports, and test the failure paths (missing folder, read-only file).

## 8. UI

- **Styling:** colours, sizes and fonts come only from `ui::theme` (`UI/Theme.h`). Drawing goes through
  `GEditLookAndFeel` where JUCE allows. No hard-coded colours.
- **Tooltips:** every interactive control has a tooltip; the status bar shows it as help text.
- **Shortcuts:** follow Ableton Live's where an equivalent exists. They're registered as commands in
  `App/MainComponent` so they show up in the menus.
- **Reuse:** reusable controls live in `UI/Widgets` (e.g. `NumberBox`, `TimeField`, `LevelMeter`, `IconButton`).
  Add new general-purpose widgets there.
- **Performance:** repaint only what changed, don't allocate in `paint()`, and drive animation from a single timer
  per view.

## 9. Tests

- **Where tests go:** every class in core, model, dsp, io, ai and engine has tests in `Tests/<Layer>/<Class>Tests.cpp`,
  using JUCE's `UnitTest` in category `"GEdit"`. New behaviour and bug fixes come with tests.
- **Determinism:** no audio device, network or wall-clock timing. Use synthetic signals and temp directories.
- **Before pushing:** `cmake --build build && ctest --test-dir build` must pass. That covers the unit tests and the
  source standards check.

## 10. Git

- Small, focused commits.
- The subject line says what changed, in the imperative and under about 72 characters. A bulleted body explains the
  notable details.
- Commit and push whenever a piece of work builds and passes its tests.
- No AI or tool attribution lines in commit messages or pull requests.
- See [CONTRIBUTING.md](../CONTRIBUTING.md) for branches and pull requests.
