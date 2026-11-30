# The standalone app

[Back to contents](index.md)

The standalone app (`TabScoreSync.exe`, in the Start menu) shows a score without a DAW. It has its own
transport and is made for practising: play a score through or repeat a few bars, slow it down and speed it
up step by step, count in before you play, and play along with the metronome click or with the audio
track that is embedded in the `.gp` file.

![The standalone app with the practice panel: bars 5–8 repeat, the speed trainer is at 70% on its third pass and the audio track plays time-stretched](../images/practice.png)

## The window

- The title bar has a **maximise** button (between minimise and close). Double-clicking the title bar,
  **Win + ↑** or dragging the window to the top of the screen maximises it too. When it is maximised, the
  same button restores the size it had before.
- When you close the app maximised, it opens maximised the next time; restoring it then gives back the
  size and position it had before it was maximised.
- When the window is maximised or restored, the score is laid out again for the new width at once, and the
  part of the score you were looking at stays in view (the bar of the cursor, or the bar at the top if you
  had scrolled away).

## Transport

- **Play / pause**: the play button or the **Space** bar.
- **Repeat**: the button with the two arrows, right of the play button, or the **L** key
  (see [Repeat](#repeat)).
- **Back to the start**: the start button or the **Home** key. With a range of bars, Home goes to the start
  of the range first; press it again to go to the start of the song.
- **Jump to a bar**: click the bar in the score, or use the arrow keys and **End** (see [Keys](#keys)).
- The cursor always follows the playback: the standalone app has no **Follow** switch (the plug-in has one,
  see [Following the DAW](sync.md#pausing-the-follow)). When you scroll the score yourself, the view stops
  scrolling with the cursor and a **Back to cursor** button appears; click it, or start playing, to follow
  the cursor again.
- The standalone app has no anchor, offset or embedding: the score simply starts at the start of the
  transport.
- Repeats and jumps are played in the score's playback order (turn off **Expand repeats**, the |: :|
  button in the second row of the toolbar, to go through the bars as printed).
- A score with a pickup bar starts with the missing beats of the pickup bar as a rest, then the pickup
  notes.

## Tempo and speed

The two icons after the word **Tempo** in the second row of the toolbar choose the tempo: **Score** (a sheet
with a note) and **Manual** (a field with a pencil).

- **Tempo: Score** plays at the tempo of the score, with its tempo changes. A score with an audio track
  plays at the tempo of the audio instead (see [The audio track](#the-audio-track)).
- **Tempo: Manual** plays at one tempo that you type (20–400 BPM, in quarter notes per minute). With
  **Tempo: Score** the BPM field is dimmed: it keeps the manual tempo for when you switch back.
- **x** sets the playback speed in percent (10–200%) on top of either tempo. Use the menu next to it for
  common values. While the [speed trainer](#speed-trainer) runs, it sets the speed and the field only
  shows it.
- A value out of range is corrected, and the message next to the toolbar says so (for example "The tempo
  is limited to 20-400 BPM."). The message goes away as soon as you enter a valid value in that field.

## Metronome

The metronome button (the metronome icon in the second row of the toolbar) turns the click on and off
(off by default). It clicks on every beat of the bar, with an
accent on the first beat, and follows the tempo, the tempo changes and the speed. In a pickup bar it
also counts the missing beats. The slider next to it sets the click volume (double-click it for the
default volume).

The button with the two crossed drum sticks, left of the metronome button, turns the
[count-in](#count-in) on and off.

The metronome exists only in the standalone app: the plug-in never makes a sound.

## The practice panel

**Practice** (the button with the gauge icon in the top row of the toolbar, left of **Info**) or the **P**
key shows and hides the practice panel at the right of the score. The score gets narrower while the panel is open and is laid out
again for the new width; the window keeps its size. When **Info** is open as well, the panel ends at the
top of the Info area and scrolls.

The panel has four sections: **Repeat**, **Count-in (C)**, **Speed trainer (T)** and **Audio track** (the
letters are the keys that switch them on and off). Its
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

Turn the count-in on with the button with the crossed drum sticks on the toolbar, the **Count-in** check
box of the practice panel, or the **C** key (all three switch the same setting). The number of bars and
**Before every pass** are set in the panel. With the count-in on, the app counts in before playing every
time you start playback:

- It clicks **Bars** bars (1–8; the menu offers 1, 2 and 4) in the time signature and at the tempo of the
  bar where playing starts (a 6/8 bar counts six eighth notes), at the current speed.
- If you paused in the middle of a bar, playing goes back to the start of that bar first.
- The count-in clicks even when the metronome is off, at the click volume.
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

The speed trainer repeats the range and raises the speed step by step. Turn it on in the practice panel or
with the **T** key. Turning it on turns **Repeat** on; turning Repeat off stops it.

- **From** and **to**: the speed of the first pass and the highest speed (10–200%).
- **Step** and **every**: how much the speed rises (1–10%) and after how many passes (1–99; 1 by default).
  If **From** is higher than **to**, the two are swapped: the trainer only raises the speed.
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
  "This audio format (AAC / M4A) is not supported yet."; for Ogg, FLAC and AIFF it says "This audio format
  (Ogg) is not supported." (with the name of the format). An audio track that is linked but not embedded
  in the file (or a video link) is not played either; the panel says why ([Troubleshooting](troubleshooting.md#the-audio-track-of-a-score-does-not-play)).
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

These keys work while the standalone window is active and no number field is being typed in (a number
field keeps the arrow keys, Home, End and the page keys for itself). Keys with Ctrl or Alt are left to
Windows.

| Key | What it does |
| --- | --- |
| **Space** | Play or pause (cancels a count-in) |
| **←** / **→** | The previous / next bar, in the order of the bar numbers |
| **↑** / **↓** | The previous / next section (the section marks of the score) |
| **Home** | Back to the start of the range, then to the start of the song |
| **End** | To the last bar of the range, then to the last bar of the song |
| **PageUp** / **PageDown** | Scroll the score by one screen (the cursor stays) |
| **L** | Repeat on or off |
| **C** | Count-in on or off |
| **T** | Speed trainer on or off (turns Repeat on) |
| **P** | Show or hide the practice panel |
| **D** | Dark score on or off (see [Viewing the score](display.md#dark-score)) |
| **[** / **]** | The bar of the cursor becomes the start / the end of the range |
| **Shift + click** | Extend the range to the clicked bar |
| Drag in the score | Choose a range of bars |

Moving with the keys works like a click on a bar: playing goes on from there (or stays paused), and the
view scrolls to the cursor if it is off screen.

- **← / →** go through the bars in the order of their numbers, to where the bar is played first. In a
  song whose bars 5–8 are repeated, → goes 5, 6, 7, 8, 9: it does not visit the repeat a second time.
  **←** goes back to the start of the bar the cursor is in first (on the second pass of a repeat, the start
  of that pass); pressed at the start of a bar (while playing: during its first beat), it goes to the
  previous bar.
- **↑ / ↓** go to the section marks of the score (the boxed names above the staff, such as "A Verse"),
  also in the order of the bars. **↑** goes back to the start of the current section first, and before the
  first section mark to the start of the song. In a score without section marks, the status bar says "This score has no sections".
- **End** goes to the start of the last bar, not to the very end of the song.
- **PageUp / PageDown** work like the mouse wheel: the view stops following the cursor and **Back to
  cursor** appears.
- The arrow keys and the page keys repeat while you hold them down.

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

After the 14-day trial (see [Licence, trial and purchase](license.md#the-trial)), the standalone app keeps
working for viewing and playing, with these limits:

- **Playback and the click** stop at the end of the 32nd bar played (a pickup bar does not count). The keys
  and a click on a bar do not go past that bar; **End** goes to the last free bar.
- **The practice features stop**: Repeat (the whole song and a range of bars), choosing a range, the
  count-in, the speed trainer and the audio track. The Repeat and count-in buttons are dimmed; **L**,
  **C**, **T**, **[**, **]**, Shift + click and dragging across bars only show a message in the status bar
  (a drag moves the cursor like a click). No range is shown on the score.
- **Practice** and **P** open a small card instead of the practice panel ("Practice needs a license", with
  **Buy...** and **Enter license...**). Escape, a click outside it, or **Practice** again closes it.
- The audio track is not played (and not loaded). When you open a file with an audio track, the status
  bar says "This file has an audio track. Playing it needs a license." The tempo still follows its sync
  points, so the cursor and the click move as they do with a license.
- **Your settings are kept**: the practice settings (the range, the count-in, the trainer, the panel) and
  the audio track settings are not changed. When you activate a license, everything works again as you
  left it.
- Viewing the score, the tracks, zoom, the view and scroll modes, the dark score, Tempo, the speed **x**,
  **Expand repeats**, the metronome and its volume keep working.
