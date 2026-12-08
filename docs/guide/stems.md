# Stems

GEdit Studio can split a track into **stems**: vocals, drums, bass and other, plus guitar and piano at the highest
quality. Each stem lands on its own track under the original, lined up to the sample, so you can mute, solo and
rearrange the parts of a record in your edit.

![The Stems section: quality and the stems to split out](../screenshots/stems.png)

Separation runs on your Mac. Nothing is uploaded.

## First time: download the models

The models aren't part of the app. They're downloaded once, the first time you need them, by a short setup wizard.
It opens by itself the first time you visit **Stems** (⌘⌥2), or when you ask for a quality whose models aren't
installed yet.

1. **Welcome**: click **Get started** (or **Not now** to come back later).
2. **Quality**: pick **Fast**, **Balanced** or **Ultra** (recommended). Each card shows the download size and how
   quick it is. You can add another quality later.
3. Click **Download** (the button shows the size, for example "Download 929 MB"). You can keep working while it runs.
   - **Cancel** stops the download but keeps what's downloaded so far. **Resume download** carries on from there.
   - If the download fails, **Try again** resumes any partial files.
   - Every file is checked against its size and checksum. A file that doesn't match is thrown away and downloaded
     again.
4. **Done**: click **Separate your first track**.

The models are kept in `~/Library/Application Support`. To manage them, see [Managing the models](#managing-the-models).

## The quality tiers

| Quality | Models | Stems | Speed | Download |
| --- | --- | --- | --- | --- |
| **Fast** | HT Demucs | Vocals, drums, bass, other, instrumental | Quickest | 85 MB |
| **Balanced** | SCNet XL | Vocals, drums, bass, other, instrumental | Medium | 115 MB |
| **Ultra** (the default) | BS-RoFormer SW for the instruments, then BS-RoFormer anvuew and Mel-Band RoFormer Kim combined for the vocals | All of the above, plus guitar and piano | Thorough | 929 MB |

- **Fast** is a quick 4-stem split, ready in seconds.
- **Balanced** gives cleaner drums and vocals than Fast, in a fraction of Ultra's time. It always runs on the CPU.
- **Ultra** is the cleanest. It only runs the models the stems you ticked need, so asking for just the vocals skips
  the instrument model, and asking for just drums and bass skips the vocal models.

The app remembers the quality you used last. See [MODELS.md](../MODELS.md) for more on the models.

## Separate a track

### From the Stems section

1. Select a track in Studio, then open **Stems** (⌘⌥2). The **TRACK** card shows which track and file it will use.
2. Under **QUALITY**, choose **Ultra**, **Balanced** or **Fast**.
3. Under **STEMS**, tick the ones you want: **Vocals**, **Drums**, **Bass**, **Other**, **Guitar**, **Piano** and
   **Instrumental** (everything but the vocals, on one track). Guitar and Piano need Ultra.
4. Click **Separate**. **Cancel** stops it, and nothing is added to the arrangement.

### From the arrangement

Right-click a clip or a track header and open **Separate Stems…**:

- **Stems Panel Choice** uses whatever is ticked in the Stems section.
- The **Fast**, **Balanced** and **Ultra** submenus each offer **Vocals + Instrumental**, **All 4 Stems** (Ultra:
  **All 6 Stems**) or **Stems Panel Choice**.

Separating from a clip works on the whole track. If the models for that quality aren't installed, the setup wizard
opens and the separation starts by itself once the download finishes. While a separation is running, the same menu
offers **Cancel Stem Separation**.

## While it separates

The status line in the Stems section and the status bar show what's happening, for example "Separating on the GPU ·
4.2× real time". Ultra runs in passes ("Pass 2 of 3").

Under the progress bar there is a row per stem, with a waveform that **fills in as the stem is separated**:

- Click a stem's play button to hear what's separated so far. Playing one stem stops the others.
- Click its waveform to start playing from there.
- Ultra fills the rows from its first pass, marked **Draft**, then refines them ("Refining (2 of 3)").

You can keep working in Studio while it runs.

## The result

The stems land on new tracks named **Vocals**, **Drums** and so on, straight below the original track. Each stem
track gets a copy of every clip on the original track, with the same positions, trims, gain and fades, so the stems
play exactly in time with your edit. The status bar shows "Added 4 stems below ...".

It's one undoable step: ⌘Z takes all the stem tracks away again. The original track is left as it was, so mute it
when you're working with the stems.

Separating the same file again with the same quality is instant: the stems are cached on disk and reused.

## GPU acceleration

On Apple Silicon the app runs the models on the GPU (through WebGPU or Core ML) when it can, and falls back to the
CPU when it can't:

- The first time a model is used, its GPU output is checked against the mix. If the GPU gives wrong results, uses too
  much memory or fails part-way, the separation carries on with the next engine and that model stays on the CPU from
  then on.
- **Settings > Models > Acceleration** chooses **Automatic (GPU)** (the default) or **CPU only**. This setting only
  appears on Macs where the GPU can be used.
- Each model's row shows the engine it uses: **GPU (WebGPU)**, **GPU (Core ML)**, **CPU**, or "Engine chosen on first
  use". **Re-test** forgets the choice and checks again next time.

## Memory

Separation streams through the track and writes the stems to disk as it goes, so long tracks don't need much memory.
Before each model loads, and as it works, the app checks there is enough free memory. If there isn't, it stops
cleanly with "Not enough free memory to separate stems right now. Close other apps or try Fast." Nothing is added,
and you can try again once you've closed some apps.

## Managing the models

**GEdit Studio > Settings...** (⌘,) > **Models** shows:

- **Models folder**, with **Reveal in Finder**.
- **Disk used**: how much space the models take and how much is free.
- One row per model: which qualities use it, its engine, whether it's **Installed**, **Partial** or **Not
  installed**, and its size. **Download** gets it; **Delete** removes it (it downloads again when it's needed).
- **Open setup wizard** to pick a quality and download its models, and **Delete all models**.

## Not done yet

- Stem export and batch separation ([#44](https://github.com/JamesFNGibbons/GEdit-Studio/issues/44)). For now,
  export a stem by soloing its track and using **File > Export Audio...**.
- Starting the separation at the playhead ("instant stems") is built into the engine, but none of the current
  models uses it yet, so every separation runs from the start of the track.

Next: [Restore](restore.md).
