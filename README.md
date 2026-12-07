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
2. Set the BPM and drag the 1.1.1 marker in the clip detail view onto the first downbeat.
3. Chop on the grid and rearrange. With **Quantise** on (the **Q** button, on by default, ⌘4), selections,
   clip moves and trims, the loop brace, the insert marker and region handles all snap to the grid size
   chosen next to it, so every cut stays in time. Hold ⌘ while dragging to bypass it once.

| Action | Shortcut |
| --- | --- |
| Play from insert marker / stop | Space |
| Continue from stop point | Shift+Space |
| Split at marker or selection | ⌘E |
| Duplicate selection | ⌘D |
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
Drag a clip by its title bar to move it, or drag its edges to trim. Cuts get 3 ms fades so they don't click.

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

```
Source/
  App/          Entry point, main window layout, commands, menus and shortcuts
  Audio/        AudioEngine (device, preview, meters) and ArrangementRenderer (pure, tested)
  Model/        BeatGrid, Clip, Edit (undoable arrangement), EditorState (selection, grid)
  UI/           Theme palette, LookAndFeel, ControlBar, StatusBar, shared waveform cache
    Arrangement/  Rulers, loop brace, clip lane, track header, zoom
    Browser/      Places, file tree, search, preview
    Detail/       Clip/Sample property boxes and sample editor
    Widgets/      NumberBox, TimeField, LevelMeter, icon buttons
Tests/          JUCE UnitTest runner for the model and renderer
```

The model layer stays independent of the UI so it can be unit tested. `gedit_core` is a CMake
INTERFACE library that both the app and the test runner compile.

## Roadmap

- [ ] Export the edit to WAV/AIFF (whole arrangement or loop region)
- [ ] Automatic BPM and downbeat detection
- [ ] Alt-drag to copy clips, clip fade handles
- [ ] Multiple tracks (e.g. an acapella over the instrumental)
- [ ] Save and load projects (`.gedit`)
- [ ] Undo/redo via `juce::UndoManager`

## License

JUCE 8+ is dual-licensed under AGPLv3 or a commercial licence, so an open-source GEdit Studio
should be released under AGPLv3 (or a compatible licence). Add a `LICENSE` file before publishing.
