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
- All of this in a practice panel at the right of the score (**P**); Repeat also on the toolbar (**L**).
- Audio device types on Windows: Windows Audio, DirectSound and ASIO
  ([details](standalone.md#audio-settings)).

### Known limitations

- Not drawn yet: chord names, chord diagrams, lyrics, slurs, fingering, barre marks and some rarer
  marks.
- In some hosts the cursor stops on a track without audio or input monitoring
  ([details](daws.md#the-cursor-stops-on-a-silent-track)).
- The audio track: M4A (AAC) audio is not supported yet; the audio plays only with **Tempo: Score** and
  **Expand repeats** on; an MP3 file without the encoder's delay information is played as decoded (its
  audio can be a few hundredths of a second late).
- macOS (VST3 and Audio Unit) will follow in a later version.
