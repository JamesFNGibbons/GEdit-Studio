# Export

Choose **File > Export Audio...** (⌘⇧R) to turn your arrangement into an audio file. You need at least one track
loaded.

<!-- screenshot: the export dialog -->

## Render: which part to export

| Choice | What you get |
| --- | --- |
| **Whole arrangement** | From bar 1 to the end of the last clip |
| **Loop** | Just the loop brace. Greyed out if there's no loop. |
| **Selection** | The current time selection. Greyed out ("Selection (none)") if nothing is selected. |

Each choice shows its start and end position in bars and beats. It remembers what you chose last time.

## Format

| Format | Notes |
| --- | --- |
| **WAV** | Uncompressed. 16-bit, 24-bit, or 32-bit float. |
| **AIFF** | Uncompressed. 16-bit or 24-bit. |
| **FLAC** | Lossless and about half the size of WAV. 16-bit or 24-bit. |
| **MP3** | Lossy and small, for quick sharing. See below. |

For WAV, AIFF and FLAC, choose a **bit depth**. **24-bit** suits most uses and **16-bit** is for CD. **32-bit float**
(WAV only) can't clip.

## Sample rate

**Project** uses the track's own sample rate, so nothing is resampled. You can also pick 44.1, 48, 88.2 or 96 kHz.

## Normalise

The export always includes your track devices and the master chain (see [Mastering](mastering.md)). On top of that
you can choose one of two kinds of normalising. Ticking one switches the other off.

**Normalise peak to -0.3 dBFS** turns the whole export up or down so that its loudest sample sits just below full
scale. It doesn't change the dynamics, so it isn't a limiter or loudness tool. Leave it off if you plan to master the
file afterwards.

**Normalise loudness to** makes the export hit a loudness target exactly:

1. Tick **Normalise loudness to** and set the target, from -30 to -4 LUFS (default **-14.0 LUFS**; double-click to get
   it back).
2. Set the **true-peak ceiling**, from -6 to 0 dBTP (default **-1.0 dBTP**).
3. Export. The app measures the export's integrated loudness (EBU R128) and turns it up or down to the target. If
   that would push the true peak over the ceiling, it runs the limiter to keep it under.

When it's done, the dialog tells you what it did, for example "Loudness-normalised from -11.2 to -14.0 LUFS, true
peak -1.0 dBTP". Streaming services play at about -14 LUFS; club masters sit nearer -8 LUFS. The settings are
remembered for next time.

Exports also compensate for any delay the master devices add, so the file starts exactly on time.

## MP3 options

When you pick MP3, the bit depth box is replaced by:

- **Bitrate**: 128, 160, 192, 224, 256 or 320 kbps. Higher sounds better and makes larger files. Use 320 kbps for
  the best quality, or 192 kbps or less for previews.
- **CBR or VBR**: CBR keeps the same bitrate throughout and plays everywhere. VBR spends more bits where the music
  needs them, so it sounds as good in a smaller file. With VBR the bitrate is the target average.
- **Title and artist**: stored in the file's ID3 tag. The title follows the file name until you edit it. The artist is
  remembered for next time. The other formats don't store tags yet, so these boxes are greyed out for them.
- MP3 files are written at 32, 44.1 or 48 kHz. 88.2 and 96 kHz are unavailable, and other rates are converted.

## Choosing the file and exporting

1. Click **Choose...** to pick the folder and file name. The line next to it shows the name, and hovering shows
   the full path.
2. Click **Export** (or press Enter). A progress bar shows how it is going.
3. **Cancel** stops the export and writes nothing. Once it's finished, the button becomes **Close** (or press Esc).

Files are written safely: the finished file appears only once it is complete, so a cancelled or failed export won't
leave a half-written file behind.

Next: [Projects](projects.md).
