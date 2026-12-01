# The audio track

[Back to contents](index.md)

A `.gp` file can contain an audio track (a backing track or a recording of the song) with sync points
that tie it to the bars. The standalone app plays it together with the score, in time with the cursor, and it
works with [repeat, the count-in and the speed trainer](practice.md). The plug-in does not play it.

## Formats and switching it on

- **Formats**: WAV and MP3. Other formats are not supported yet; for an M4A (AAC) file the panel says
  "This audio format (AAC / M4A) is not supported yet."; for Ogg, FLAC and AIFF it says "This audio format
  (Ogg) is not supported." (with the name of the format). An audio track that is linked but not embedded
  in the file (or a video link) is not played either; the panel says why ([Troubleshooting](troubleshooting.md#the-audio-track-of-a-score-does-not-play)).
- **Audio track** in the [practice panel](practice.md#the-practice-panel) switches the audio on and off; the
  slider sets its volume (80% by default). Both are saved.
- The audio is read when the file is opened (up to 30 minutes) and converted to the sample rate of the
  audio device.

## Tempo and speed

- **Tempo**: a score with an audio track follows the tempo of its sync points (the Tempo row of the
  **Info** area ends with "from the score (sync points)"), also while the audio is switched off, so the cursor and the click move the same
  way with the audio on or off.
- The audio plays only with **Tempo: Score** and **Expand repeats** on; otherwise the panel says "Audio
  needs Tempo: Score" or "Audio needs Expand repeats". "Audio needs sync points on the play order" means
  that none of the sync points of the file lies on the bars as they are played.
- At other speeds than 100% the audio is time-stretched: the speed changes, the pitch does not ("Time-
  stretched to 70% (pitch kept)"). Very slow speeds sound a little smeared.

## Where it starts and stops

- Playing from the start begins at bar 1 of the score: audio before bar 1 (an intro before the first bar)
  is not played. If the audio starts later than bar 1, it is silent until the audio starts, and after the
  end of the audio.
- During a [count-in](practice.md#count-in) only the clicks sound; the audio starts with the score.
- [Repeat](practice.md#repeat), the [speed trainer](practice.md#speed-trainer) and the click work with the
  audio as without it.

## MP3 files

An MP3 file that carries the encoder's delay information (as most encoders write it) is played with that
delay removed. An MP3 file without that information is played as it is decoded, so its audio can be a
few hundredths of a second late.

## After the trial

The audio track needs a license once the 14-day trial is over; see
[The trial in the standalone app](standalone.md#the-trial).
