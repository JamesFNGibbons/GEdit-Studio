# Restore

Restore cleans up old and damaged recordings: clicks and pops from a scratched record, the crackle of worn vinyl,
tape hiss, mains hum and clipped peaks. It works on a whole track's audio file and never changes the original: it
renders a restored copy, and you can switch back to the original at any time.

![The Restore view under the arrangement: the score and findings, the modes and the five repair modules](../screenshots/studio.png)

## Open the Restore view

The panel under the arrangement has two tabs, **Clip** and **Restore**. Click **Restore** to work on a track.

- The Restore view follows the focused clip's track, otherwise the selected track, otherwise the first track with
  clips.
- You can also right-click a clip or a track header and choose **Restore…**. This selects the track, goes to the
  Studio section and opens the Restore tab.
- The tab you chose is remembered next time you open the app. ⌘⌥L shows or hides the bottom panel.

If the panel is narrow, the cards scroll sideways.

<!-- screenshot: the Restore tab with the assessment, mode, processors, A/B and Restore cards -->

## 1. Check the quality

The first card shows how clean the track is. Showing a track that hasn't been checked yet starts the analysis
automatically; **Analyse** (or **Re-analyse**) runs it again.

- **Score**: 0 to 100, higher is cleaner, with a word: **Excellent** (85 or more), **Good** (70 or more), **Fair**
  (50 or more) or **Poor**. The ring is green, yellow or red to match.
- **Source guess**: Vinyl, Lossy MP3, Tape or Digital.
- **Findings**: one plain sentence per problem, with a red (major), yellow (minor) or grey (for information) dot.
  For example "Clicks: about 40 per minute, typical of worn vinyl." or "Hum: 50 Hz mains hum with harmonics, about
  48 dB below the music."

It checks for clicks, crackle, hiss and the noise floor, mains hum, clipping, a limited bandwidth (a sign of a lossy
MP3 or AAC), DC offset and out-of-phase stereo.

### Markers on the clips

Where it finds clicks, crackle or clipping, the clips show a faint coral band with a coral tick along the bottom.
Click near the bottom of the waveform on a marker to move the playhead there, then listen. Clips that already play
restored audio show no markers, and get a green **R** badge in their title bar instead.

## 2. Pick a mode

The **Mode** card sets the processors for you:

| Mode | What it switches on |
| --- | --- |
| **Auto** | Whatever the analysis found, at a strength to match. Before an analysis: light de-click and de-hiss. |
| **Vinyl** | De-click, de-crackle and a little de-hiss |
| **Tape** | De-hiss, de-hum and a little de-click |
| **Old MP3** | De-clip and a little de-hiss |
| **CD / Digital** | De-clip and a little de-click |
| **Gentle** | Light de-click and de-hiss |
| **Custom** | Starts with everything off, so you choose |

Turning any knob or power button switches the mode to **Custom**. The mode and settings are remembered for each file
while the app is open.

## 3. Adjust the processors

There is a card for each processor. Each has an **ON** button, one strength knob (double-click it for 50%) and a
badge showing what the analysis found, such as "~40/min", "50 Hz" or "none found".

| Processor | What it does | What strength changes |
| --- | --- | --- |
| **De-click** | Finds clicks and pops from scratches and dust and rebuilds the audio underneath them | How small a click it goes after |
| **De-crackle** | Smooths the dense, fine crackle of worn records without dulling drums | How much it removes |
| **De-hiss** | Lowers steady background hiss from tape and old transfers | How far the noise is pushed down |
| **De-hum** | Removes 50 or 60 Hz mains hum and its overtones with very narrow filters | How many overtones, and how deep |
| **De-clip** | Redraws the flattened peaks of clipped audio and turns the output down just enough to fit them | How readily a flat top counts as clipped |

De-hum finds whether the hum is at 50 or 60 Hz by itself, so there is nothing to set.

## 4. Compare before and after

On the **A/B Preview** card:

1. Put the playhead where you want to listen, or select up to 30 seconds of time.
2. Click **Preview**. It renders about 10 seconds around the playhead (or your selection), then loops the restored
   version.
3. Click **Original**, **Restored** or **Difference** to switch. The switch happens at the same point in the loop,
   with no click. Click the lit button again to stop.

The restored version is level-matched to the original, so you're comparing the repair rather than a change in
volume. **Difference** plays only what the restoration removes: you should hear clicks, hiss and hum, not the music.
If you can hear the music in it, turn the strength down.

Changing a setting throws the preview away; click **Render Again**. Leaving the Restore tab stops the preview.

## 5. Restore the track

On the **Restore** card, click **Restore Track**. A progress bar shows how it's going, and **Cancel** stops it.

When it's done, every clip that played the original file plays the restored copy instead. The original is kept:

- **Switch to Original** and **Use Restored** on the card swap between the two.
- Right-click a clip or a track header and choose **Use Original** or **Use Restored** to do the same.
- ⌘Z undoes the restore.

Restoring the same file with the same settings again is instant, because the render is cached. **Restore Again**
replaces the earlier restored version.

## The Restore section

![The Restore section: every track with its quality score, Analyse All and Restore All](../screenshots/restore.png)

The **Restore** section (⌘⌥3) shows every track at a glance: its file and source guess, its score out of 100, and
whether it plays the original or the restored version. Click a row to open that track in the Restore view under the
arrangement.

- **Analyse All** checks every file.
- **Restore All** restores every track in Auto mode, one after another. Tracks already playing restored audio are
  skipped. Each track is its own undo step.

## Not done yet

- A spectrogram view and spectral repair ([#53](https://github.com/JamesFNGibbons/GEdit-Studio/issues/53)).
- Stereo restoration ([#54](https://github.com/JamesFNGibbons/GEdit-Studio/issues/54)). Out-of-phase stereo and DC
  offset are reported but not fixed yet.
- AI restoration models ([#55](https://github.com/JamesFNGibbons/GEdit-Studio/issues/55)). Old MP3 mode can't
  rebuild the lost top end of a lossy file.

Next: [Devices and effects](devices.md).
