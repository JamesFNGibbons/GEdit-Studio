# GEdit Studio

An open-source, Ableton-inspired editor for making quick DJ edits. Load a track, set its beat grid,
chop it on the grid, and rearrange or cut sections to make shorter, mix-ready versions.

Built with C++20 and [JUCE](https://juce.com).

## Status

Early scaffold. It currently does this:

- Opens an audio file (WAV, AIFF, FLAC, Ogg, MP3) with the **Open** button or by dragging it onto the window
- Shows the waveform with a beat grid overlay (bars are brighter than beats)
- Plays and stops with **Space**. Clicking the waveform seeks to the nearest beat
- Lets you edit the BPM in the transport bar
- Splits the clip at the playhead (snapped to the beat) with **Cmd+E**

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

## Layout

```
Source/
  App/      Application entry point and main window/component
  Audio/    AudioEngine: device management and playback
  Model/    BeatGrid, Clip, Edit (the arrangement; no UI or audio-device code)
  UI/       WaveformView, TransportBar
Tests/      JUCE UnitTest runner for the model layer
```

The model layer stays independent of the UI so it can be unit tested. `gedit_core` is a CMake
INTERFACE library that both the app and the test runner compile.

## Roadmap

- [ ] Render the clip arrangement in the engine, not just the raw source
- [ ] Timeline view showing arranged clips separately from the source waveform
- [ ] Select, delete, duplicate and drag clips on the grid
- [ ] BPM detection and grid nudging (set downbeat, tap tempo)
- [ ] Grid resolution control (1/16 to 4 bars)
- [ ] Short fades at cut points to avoid clicks
- [ ] Loop region with export of the edit to WAV/AIFF
- [ ] Save and load projects (`.gedit`)
- [ ] Undo/redo via `juce::UndoManager`

## License

JUCE 8+ is dual-licensed under AGPLv3 or a commercial licence, so an open-source GEdit Studio
should be released under AGPLv3 (or a compatible licence). Add a `LICENSE` file before publishing.
