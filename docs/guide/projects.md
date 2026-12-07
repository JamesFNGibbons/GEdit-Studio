# Projects

A **project** is a `.gedit` file. It stores your arrangement (clips, tracks, fades, grids, loop and mixer settings).
It does **not** contain the audio. It points to your audio files, so keep them where they are, or expect to be asked
where they went.

## Saving and opening

- **⌘S** saves. The first time, it asks where to put the `.gedit` file.
- **⌘⇧S** saves a copy under a new name.
- **⌘O** opens a project or an audio file. Opening an audio file when you already have an edit adds it as a new
  track, rather than replacing your work. Opening a project replaces it, after asking about unsaved changes.

An asterisk after the name in the window title (for example `My Edit*`) means there are unsaved changes. If you
open something else or quit with unsaved changes, the app asks whether to **Save**, **Don't Save** or **Cancel**.

The automatic tempo detection that runs when you load a track doesn't count as an unsaved change.

## When audio files have moved

If you move or rename an audio file, the project can't find it. When you open the project, the app asks you to
**Locate** each missing file, one at a time. Pick the file in its new place and the project opens as normal.

Because it's changed, the project then counts as unsaved. Save it (⌘S) to remember the new location.

If you cancel the dialog, the project isn't opened, and the status bar says which file is missing.

## Autosave and crash recovery

The app quietly saves a recovery copy of your work every 30 seconds, but only when something has changed. You
can change how often, or turn it off, in **Settings > General** (⌘,). It isn't
your project file, so it never overwrites your saved work. It is deleted when you save or quit normally.

If the app quits unexpectedly (a crash, or a power cut), the next launch shows **Recover unsaved work?** with the
project name and the time of the autosave:

- **Recover** reopens your work as it was. It counts as unsaved, so press ⌘S to keep it.
- **Discard** deletes the recovery copy.
- **Not Now** leaves it for next time.

If the recovered work uses audio files that have moved, you'll be asked to locate them first. Cancelling doesn't lose
the recovery copy.

Recovery copies live in a **GEdit Studio Recovery** folder next to the app's settings.

Back to the [guide index](README.md).
