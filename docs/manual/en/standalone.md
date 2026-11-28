# The standalone app

[Back to contents](index.md)

The standalone app (`TabScoreSync.exe`, in the Start menu) shows a score without a DAW. It has its own
transport and is made for practising: play a score through or repeat a few bars, slow it down and speed it
up step by step, count in before you play, and play along with the metronome click or with the audio
track that is embedded in the `.gp` file.

![The standalone app with the practice panel: bars 5–8 repeat, the speed trainer is at 70% on its third pass and the audio track plays time-stretched](../images/practice.png)

## Transport

- **Play / pause**: the play button or the **Space** bar.
- **Repeat**: the button with the two arrows, right of the play button, or the **L** key
  (see [Repeat](#repeat)).
- **Back to the start**: the start button or the **Home** key. With a range of bars, Home goes to the start
  of the range first; press it again to go to the start of the song.
- **Jump to a bar**: click the bar in the score.
- The standalone app has no anchor, offset or embedding: the score simply starts at the start of the
  transport.
- Repeats and jumps are played in the score's playback order (turn off **Expand repeats** to go
  through the bars as printed).
- A score with a pickup bar starts with the missing beats of the pickup bar as a rest, then the pickup
  notes.

## Tempo and speed

- **Tempo: Score** plays at the tempo of the score, with its tempo changes. A score with an audio track
  plays at the tempo of the audio instead (see [The audio track](#the-audio-track)).
- **Tempo: Manual** plays at one tempo that you type (20–400 BPM, in quarter notes per minute).
- **x** sets the playback speed in percent (10–200%) on top of either tempo. Use the menu next to it for
  common values. While the [speed trainer](#speed-trainer) runs, it sets the speed and the field only
  shows it.

## Metronome

**Click** turns the metronome on and off (off by default). It clicks on every beat of the bar, with an
accent on the first beat, and follows the tempo, the tempo changes and the speed. In a pickup bar it
also counts the missing beats. The slider next to it sets the click volume (double-click it for the
default volume).

The metronome exists only in the standalone app: the plug-in never makes a sound.

## The practice panel

**Practice** (in the top row of the toolbar, left of **Info**) or the **P** key shows and hides the
practice panel at the right of the score. The score gets narrower while the panel is open and is laid out
again for the new width; the window keeps its size. When **Info** is open as well, the panel ends at the
top of the Info area and scrolls.

The panel has four sections: **Repeat**, **Count-in**, **Speed trainer** and **Audio track**. Its
settings are saved and come back the next time you start the app (the progress of the speed trainer
does not: it starts again from the first speed).

## Repeat

With **Repeat** on, playing goes on from the start of the range when it reaches the end of it, without a
gap: the click (and the audio track) carry on in time. The range is either the **Whole song** or a range
of **Bars**.

- **Whole song**: from the very start of the score (with the missing beats of a pickup bar) to its end.
- **Bars**: from the first beat of the first bar of the range to the end of its last bar.

With Repeat on and a range of bars, pressing play starts at the start of the range when the cursor is outside it
(before it or after it); inside the range, playing goes on from where it is. A click on a bar while
playing moves there as usual.

The status bar shows the range and the pass, for example "Repeat bars 5–8 · Pass 3".

### Choosing a range of bars

- **Drag across bars** in the score: press on the first bar and release on the last. This also turns
  **Repeat** on. (A click without moving still jumps to the bar.)
- **Shift + click** a bar: the range runs from the start of the current range (or the bar of the cursor)
  to the bar you click. This also turns Repeat on.
- Type the first and the last bar number in the **Bars** fields of the panel (the bar numbers printed in
  the score). Choosing **Bars** before there is a range makes the bar of the cursor the range.
- **[** and **]** (or the two buttons next to the fields) make the bar of the cursor the start or the end
  of the range, and turn Repeat on.
- Drag the **markers** above the first and the last bar of the range: they snap to the bar lines.

The range is shown as a light blue band over its bars (fainter while Repeat is off).

In a score with repeats, a range starts the first time its first bar is played and ends the first time
its last bar is played after that. A range inside a repeated section therefore covers its first pass
only; to practise both passes, end the range on a bar after the repeat. Hover over **Bars** in the panel
to see which part of the playback order the range covers.

The range belongs to the score: opening another file clears it (reopening the same file keeps it).

## Count-in

With **Count-in** on, the app counts in before playing every time you start playback:

- It clicks **Bars** bars (1–8; the menu offers 1, 2 and 4) in the time signature and at the tempo of the
  bar where playing starts (a 6/8 bar counts six eighth notes), at the current speed.
- If you paused in the middle of a bar, playing goes back to the start of that bar first.
- The count-in clicks even when **Click** is off, at the click volume.
- The cursor waits at the start of the bar. A big countdown appears over the score, and the status bar
  shows, for example, "Count-in 3 of 4 · Bar 5".
- Press **Space** during the count-in to cancel it.
- At the start of a score with a pickup bar, the count-in goes on through the missing beats of the pickup
  bar (for a one-beat pickup in 4/4: "1 2 3 4 / 1 2 3", then the pickup).
- A click on a bar while playing does not count in.

With **Before every pass** on, the app counts in again each time Repeat goes back to the start of the
range (at the speed of the next pass when the speed trainer is on).

![The count-in before bar 5](../images/count-in.png)

## Speed trainer

The speed trainer repeats the range and raises the speed step by step. Turning it on turns **Repeat** on;
turning Repeat off stops it.

- **From** and **to**: the speed of the first pass and the highest speed (10–200%).
- **Step** and **every**: how much the speed rises (1–10%) and after how many passes (1 by default).
- **At the end**: **Keep** goes on repeating at the highest speed; **Stop** stops after one pass at the
  highest speed (press play to start again from the first speed).

The speed changes exactly when playing goes back to the start of the range. While the trainer runs, the
**x** field of the toolbar only shows the speed (with a blue frame); when it stops, the speed you had
before comes back. The panel shows the progress ("Pass 3 · 70%" and one segment per speed), and
**Restart** starts again from the first speed. Changing the settings while playing starts again from the
first speed at the next pass; pausing and **Home** do not.

## The audio track

A `.gp` file can contain an audio track (a backing track or a recording of the song) with sync points
that tie it to the bars. The standalone app plays it together with the score.

- **Formats**: WAV and MP3. Other formats are not supported yet; for an M4A (AAC) file the panel says
  "This audio format (AAC / M4A) is not supported yet." An audio track that is linked but not embedded in
  the file (or a video link) is not played either; the panel says why.
- **Audio track** in the panel switches the audio on and off; the slider sets its volume (80% by
  default). Both are saved.
- **Tempo**: a score with an audio track follows the tempo of its sync points (the Tempo row of the
  **Info** area ends with "from the score (sync points)"), also while the audio is switched off, so the cursor and the click move the same
  way with the audio on or off.
- The audio plays only with **Tempo: Score** and **Expand repeats** on; otherwise the panel says "Audio
  needs Tempo: Score" or "Audio needs Expand repeats". "Audio needs sync points on the play order" means
  that none of the sync points of the file lies on the bars as they are played.
- At other speeds than 100% the audio is time-stretched: the speed changes, the pitch does not ("Time-
  stretched to 70% (pitch kept)"). Very slow speeds sound a little smeared.
- Playing from the start begins at bar 1 of the score: audio before bar 1 (an intro before the first bar)
  is not played. If the audio starts later than bar 1, it is silent until the audio starts, and after the
  end of the audio.
- During a [count-in](#count-in) only the clicks sound; the audio starts with the score.
- Repeat, the speed trainer and the click work with the audio as without it.
- The audio is read when the file is opened (up to 30 minutes) and converted to the sample rate of the
  audio device.
- An MP3 file that carries the encoder's delay information (as most encoders write it) is played with that
  delay removed. An MP3 file without that information is played as it is decoded, so its audio can be a
  few hundredths of a second late.

## Keys

These keys work while the standalone window is active and no number field is being typed in:

| Key | What it does |
| --- | --- |
| **Space** | Play or pause (cancels a count-in) |
| **Home** | Back to the start of the range, then to the start of the song |
| **L** | Repeat on or off |
| **P** | Show or hide the practice panel |
| **[** / **]** | The bar of the cursor becomes the start / the end of the range |
| **Shift + click** | Extend the range to the clicked bar |
| Drag in the score | Choose a range of bars |

## Audio settings

The click and the audio track are played through the audio output device chosen in **Options >
Audio/MIDI Settings…** (the button at the top of the window). The standalone app does not open any audio
input, so it does not ask for microphone access.

On Windows, the audio device types are **Windows Audio** (also in an exclusive mode and a low latency
mode), **DirectSound** and **ASIO®**. We recommend **Windows Audio** or **ASIO**:

- **Windows Audio** works with every sound device and needs no extra driver. It plays at the sample rate
  that Windows has set for the device (for example 48 kHz), and only that rate can be chosen. To use
  another rate (such as 44.1 kHz), change the default format of the device in the Windows sound settings.
  The audio track plays at any device rate (it is converted when the file is opened).
- **ASIO** needs an ASIO driver: the one that comes with your audio interface, or a generic driver such as
  ASIO4ALL or FlexASIO. Choose the driver under **Device**; the sample rates and buffer sizes are those that
  the driver offers.
- **DirectSound** works as well.

With any device type, a large **buffer size** delays the sound. If the click or the audio sounds late,
choose a smaller buffer (for example 256 samples). If the sound crackles, choose a slightly larger one.
The cursor is drawn where the sound is heard, so it agrees with what you hear.

If the status bar shows "Audio device is not running", choose a working output device in the audio
settings.

## The standalone app and a DAW at the same time

The standalone app and the plug-in can run at the same time, but some audio drivers (for example ASIO
drivers, or Windows Audio in its exclusive mode) can be used by only one program at a time. If the DAW
loses its audio device, close the standalone app or choose a different output device in it.

## The trial

After the 14-day trial, playback in the standalone app stops at the end of the 32nd bar played (a pickup
bar does not count; see
[Licence, trial and purchase](license.md#the-trial)). The limit is decided by position:

- A range of bars within the first 32 bars can be repeated, with the count-in and the speed trainer, as
  often as you like. A range cannot be chosen past the limit (it is cut at the last free bar, with a
  message), and the whole song repeats only if it has 32 bars or fewer.
- The bars of a count-in do not count.
- The audio track stops where the transport stops; there is no separate time limit for it.
