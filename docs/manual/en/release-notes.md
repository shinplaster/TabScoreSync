# Release notes

[Back to contents](index.md)

## 1.0.0 — *(release date)*

The first release, for Windows (VST3 plug-in and standalone app).

<!-- TODO(release): copy the final 1.0.0 release notes here (the draft is kept with the release
     checklist). -->

### The standalone app: practising and the audio track

- **Repeat** the whole song or a range of bars, chosen by dragging across bars in the score, with
  Shift + click, by bar number or with **[** and **]**; the range is shown on the score
  ([details](standalone.md#repeat)).
- **Count-in** of 1–8 bars before playing, also before every pass of a repeat
  ([details](standalone.md#count-in)).
- **Speed trainer**: repeats the range and raises the speed step by step
  ([details](standalone.md#speed-trainer)).
- Plays the **audio track** embedded in a `.gp` file (WAV or MP3) in time with the score, following its
  sync points; at other speeds it is time-stretched with the pitch kept
  ([details](standalone.md#the-audio-track)).
- All of this in a practice panel at the right of the score (**P**); Repeat (**L**) and the count-in (**C**)
  also on the toolbar, next to the metronome.
- **Keys** to move through the score: ← → bar by bar, ↑ ↓ section by section, Home and End, PageUp and
  PageDown; **T** for the speed trainer ([details](standalone.md#keys)).
- The window can be **maximised**, and opens maximised again the next time
  ([details](standalone.md#the-window)).
- The cursor always follows the playback (the standalone app has no Follow switch).
- Audio device types on Windows: Windows Audio, DirectSound and ASIO
  ([details](standalone.md#audio-settings)).

### Both versions

- **Dark score**: the moon button at the right end of the toolbar shows the score on dark paper (**D** in the
  standalone app) ([details](display.md#dark-score)).
- Icons on the toolbar for Open, zoom, the Page and Row views, tablature and standard notation (also in the
  track list), Scroll (Page and Smooth), Expand repeats (now a button) and Info; in the standalone app also
  for Tempo (Score and Manual) and before the text of Practice; in the plug-in also for Follow, Embed score
  in project, Apply and the offset's − and +, and the anchor button is **Set bar 1** with an icon. The About
  box shows the app icon and scrolls when the window is short.

### The trial

- For 14 days every feature works. After that the cursor of the plug-in follows the first 32 bars played of each
  song, and the standalone app plays the first 32 bars without its practice features (repeat, ranges, the count-in,
  the speed trainer, the audio track and the practice panel); saved settings are kept
  ([details](license.md#the-trial)).

### Known limitations

- Not drawn yet: chord names, chord diagrams, lyrics, slurs, fingering, barre marks and some rarer
  marks.
- In some hosts the cursor stops on a track without audio or input monitoring
  ([details](daws.md#the-cursor-stops-on-a-silent-track)).
- The audio track: M4A (AAC) audio is not supported yet; the audio plays only with **Tempo: Score** and
  **Expand repeats** on; an MP3 file without the encoder's delay information is played as decoded (its
  audio can be a few hundredths of a second late).
- macOS (VST3 and Audio Unit) will follow in a later version.
