# The standalone app

[Back to contents](index.md)

The standalone app (`TabScoreSync.exe`, in the Start menu) shows a score without a DAW. It has its own
transport and is made for practising: play a score through or repeat a few bars, slow it down and speed it
up step by step, count in before you play, and play along with the metronome click or with the audio
track that is embedded in the `.gp` file.

This page covers the window, the transport, the tempo, the metronome, the keys, the audio settings and the
trial. The practice features have their own pages:

- [Practising: repeat, count-in, speed trainer](practice.md), with the practice panel
- [The audio track](audio-track.md) that is embedded in a `.gp` file

To use TabScoreSync inside a DAW instead, see [The plug-in](plugin.md). How a score is shown (the toolbar,
tracks, zoom, dark score) is the same in both and is described in [Viewing the score](display.md).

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
  (see [Repeat](practice.md#repeat)).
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
  plays at the tempo of the audio instead (see [The audio track](audio-track.md)).
- **Tempo: Manual** plays at one tempo that you type (20–400 BPM, in quarter notes per minute). With
  **Tempo: Score** the BPM field is dimmed: it keeps the manual tempo for when you switch back.
- **x** sets the playback speed in percent (10–200%) on top of either tempo. Use the menu next to it for
  common values. While the [speed trainer](practice.md#speed-trainer) runs, it sets the speed and the field only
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
[count-in](practice.md#count-in) on and off.

The metronome exists only in the standalone app: the plug-in never makes a sound.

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
