# GEdit Studio: notes for AI assistants

Open-source, Ableton-inspired C++20/JUCE 9 app for chopping tracks into DJ edits. The full rules are in
`docs/CODING_STANDARDS.md`; this is the short version.

## Must do
- **Licence header** on every source, CMake, script and config file (GPL-3.0-or-later, one `Author:` line per
  contributor, Created and Modified dates). Create files with `tools/new_source.py Layer/Path/Name [--test]`.
- **When you edit a file:**
  - set its `Modified:` date to today
  - if the person you're working for (git `user.name`) isn't listed, add their `Author:` line below the others
  - never remove, replace or reorder existing `Author:` lines, and never change `Created:`
- **Respect the layers:** core → model → dsp → io → engine → ui → app. Each is one folder, one CMake target
  (`gedit_<layer>`) and one namespace (`gedit::<layer>`). Never include upward. Qualify lower-layer names
  (`model::Edit`) and forward-declare in their own namespace.
- **Effects** implement `dsp::Effect`, use `Parameter`/`ParameterSet` and register with `GEDIT_REGISTER_EFFECT`.
- **All file access goes through `io`.** Writes go via `io::AtomicFileWriter`, settings via `io::AppSettings`.
- **Real-time code** must not allocate, lock, do I/O or log. Hand data across threads with
  `core::LockFreePublisher` or atomics.
- **All document changes go through `model::Edit`** so they are undoable.
- **UI** gets colours, sizes and fonts from `ui::theme` only, and every control has a tooltip.
- **Before committing:** run `clang-format -i` on changed files, then
  `cmake --build build && ctest --test-dir build`. Zero warnings; `SourceStandards` must pass.
- **Commit and push** to `origin/main` at each working milestone. **No AI or co-author attribution lines.**

## Handy
- Build: `cmake -S . -B build -G Ninja && cmake --build build`
- Run: `open "build/GEditStudio_artefacts/Debug/GEdit Studio.app" --args <audio file>`
- Screenshot of the UI without screen-recording permission (Debug builds):
  `GEDIT_SNAPSHOT=/tmp/shot.png "build/GEditStudio_artefacts/Debug/GEdit Studio.app/Contents/MacOS/GEdit Studio" <file>`
