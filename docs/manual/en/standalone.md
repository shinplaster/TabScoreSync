# The standalone app

[Back to contents](index.md)

The standalone app (`TabScoreSync.exe`, in the Start menu) shows a score without a DAW. It has its own
transport, so you can play a score through, practise at a slower speed and use a metronome click.

<!-- TODO(screenshot): the standalone window with the transport row -->

## Transport

- **Play / pause**: the play button or the **Space** bar.
- **Back to the start**: the start button or the **Home** key.
- **Jump to a bar**: click the bar in the score.
- The standalone app has no anchor, offset or embedding: the score simply starts at the start of the
  transport.
- Repeats and jumps are played in the score's playback order (turn off **Expand repeats** to go
  through the bars as printed).
- A score with a pickup bar starts with the missing beats of the pickup bar as a rest, then the pickup
  notes.

## Tempo and speed

- **Tempo: Score** plays at the tempo of the score, with its tempo changes.
- **Tempo: Manual** plays at one tempo that you type (20–400 BPM, in quarter notes per minute).
- **x** sets the playback speed in percent (10–200%) on top of either tempo. Use the menu next to it for
  common values.

## Metronome

**Click** turns the metronome on and off (off by default). It clicks on every beat of the bar, with an
accent on the first beat, and follows the tempo, the tempo changes and the speed. In a pickup bar it
also counts the missing beats. The slider next to it sets the click volume (double-click it for the
default volume).

The metronome exists only in the standalone app: the plug-in never makes a sound.

## Audio settings

The metronome is played through the audio output device chosen in **Options > Audio/MIDI Settings…**
(the button at the top of the window). The standalone app does not open any audio input, so it does not
ask for microphone access.

On Windows, choose **Windows Audio** or **ASIO®** as the audio device type:

- **Windows Audio** works with every sound device and needs no extra driver.
- **ASIO** gives the lowest latency. It needs an ASIO driver: the one that comes with your audio
  interface, or a generic driver such as ASIO4ALL or FlexASIO. Choose the driver under **Device**; the
  sample rate and the buffer size are those that the driver offers (a smaller buffer means less latency).
- Avoid **DirectSound**: its large latency makes the click and the audio of the score sound late.

If the status bar shows "Audio device is not running", choose a working output device in the audio
settings.

## The standalone app and a DAW at the same time

The standalone app and the plug-in can run at the same time, but some audio drivers (for example ASIO
drivers) can be used by only one program at a time. If the DAW loses its audio device, close the
standalone app or choose a different output device in it.
