# Troubleshooting

[Back to contents](index.md)

Problems with the plug-in come first, then the problems of both versions (a file that does not open), then the
standalone app, then the installer:

- **Plug-in**: [the plug-in does not appear](#the-plug-in-does-not-appear-in-my-daw),
  [the cursor does not move](#the-cursor-does-not-move), [the cursor is in the wrong bar](#the-cursor-is-in-the-wrong-bar),
  [the cursor is early or late](#the-cursor-is-a-little-early-or-late)
- **Both**: [a file does not open](#a-file-does-not-open)
- **Standalone app**: [the sound is late or crackles](#the-standalone-app-sounds-late-or-crackles),
  [the audio track does not play](#the-audio-track-of-a-score-does-not-play)
- **Installer**: [in use](#the-installer-says-the-plug-in-is-in-use), [Windows warns](#windows-warns-about-the-installer)
- **For support**: [the diagnostic log](#diagnostic-log-for-support)

## The plug-in does not appear in my DAW

- Check that the VST3 plug-in was selected in the installer and that
  `C:\Program Files\Common Files\VST3\TabScoreSync.vst3` exists.
- Let your DAW rescan its VST3 plug-ins. Some DAWs keep a list of plug-ins that failed once: reset or
  re-enable TabScoreSync there.
- TabScoreSync is 64-bit only.

## The cursor does not move

Look at the status bar at the bottom of the window:

- **No host transport**: the DAW has not sent a playhead position yet. Start playback once.
- **Host is not processing audio**: the DAW stopped running the plug-in, usually because the track is
  silent or the transport is stopped. Insert TabScoreSync on a track with audio, or turn on input
  monitoring for its track ([details](daws.md#the-cursor-stops-on-a-silent-track)).
- **No audio from the host: add a clip or turn on input monitoring** (in the right part of the status bar): the
  DAW has not run the plug-in yet. Add an audio clip to the track, or turn on input monitoring for it
  ([details](daws.md#the-cursor-stops-on-a-silent-track)).
- **Follow paused**: turn **Follow** on.
- **Waiting for bar 1 (before start)**: the playhead is before the anchor bar. Check the anchor.
- **End of score**: the playhead is after the end of the score. Check the anchor.

If the cursor moves but the view does not, you have scrolled the view yourself: click **Back to
cursor**.

## The cursor is in the wrong bar

- Check the anchor ("score bar 1 = DAW bar N", see [Following the DAW](sync.md#the-anchor-where-the-score-starts)).
- **Everything is one bar off, and the DAW numbers its bars from 0** (or with another offset):
  TabScoreSync counts the first bar of the DAW's timeline as bar 1, whatever the DAW's ruler shows. Use
  **Set bar 1**, or add the difference to the **DAW bar** number
  ([details](sync.md#the-anchor-where-the-score-starts)).
- Check that the DAW's tempo map and time signatures match the song. TabScoreSync follows the DAW's
  bars, so a song with a tempo change needs the same tempo change in the DAW project.
- **The score has a pickup bar and everything is one bar off**: bar 1 is the first full bar, and the
  pickup sits at the end of the DAW bar before the anchor bar
  ([details](sync.md#scores-with-a-pickup-bar-anacrusis)).
- Repeats: with **Expand repeats** on, the score is followed in its expanded playback order. If your DAW
  arrangement plays the bars in another order, the cursor and the music part ways.
- A warning "Time signature: DAW x/y, score x/y" means the bar lengths differ at the playhead.

## The cursor is a little early or late

Adjust the **Offset** in milliseconds: positive values move the cursor ahead, negative values behind
([details](sync.md#display-offset)).

## A file does not open

The message in the status bar says why:

| Message (end) | What to do |
|---|---|
| "this is not a supported .gp file (a GP7/GP8 file is required)" | The file is from an older Guitar Pro (`.gpx`, `.gp5`…) or another program. Open it in Guitar Pro 7/8 and save it as `.gp`. |
| "the score data inside the file is not readable" | The file is damaged or not a Guitar Pro file. Save it again from Guitar Pro. |
| "the file contains no bars" | The score is empty. |
| "the file is too large or too complex" | The file exceeds TabScoreSync's safety limits (very large scores). Split the score, or remove tracks you do not need. |
| "out of memory" | Close other programs, or open a smaller score. |
| "File not found: …" (ends with "Please open it again.") | There is no file at that path (for example, it has been moved or deleted). Open it again from where it is now. |
| "Score file not found: …" (ends with "Showing the copy saved in the project.") | A project was opened and the file at its saved path is gone. You see the copy embedded in the project. To use the file again, open it from its new place ([Embedding the score](embed.md)). |

## The standalone app sounds late or crackles

The click and the audio track are delayed by the buffer of the audio device. In **Options > Audio/MIDI
Settings…**, choose a smaller buffer size (for example 256 samples); if the sound then crackles, choose a
slightly larger one. Windows Audio or ASIO is recommended ([details](standalone.md#audio-settings)).

## The audio track of a score does not play

The **Audio track** section of the practice panel says why:

| Message | What to do |
|---|---|
| "Audio needs Tempo: Score" | Choose **Tempo: Score**. |
| "Audio needs Expand repeats" | Turn **Expand repeats** on. |
| "Audio needs sync points on the play order" | None of the file's sync points lies on the bars as they are played. Check the sync points of the audio in the program that made the file. |
| "This audio format (AAC / M4A) is not supported yet." | The audio is in a format that TabScoreSync cannot read yet. WAV and MP3 are supported. |
| "This audio format (Ogg) is not supported." (also FLAC and AIFF) | TabScoreSync plays WAV and MP3 only. |
| "The audio track is not in a format that can be read." / "The audio track cannot be read …" | The audio is damaged or in a variant that TabScoreSync cannot read. Save the `.gp` file again from the program that made it. |
| "The audio track is longer than 30 minutes." | TabScoreSync plays audio tracks of up to 30 minutes. |
| "This audio track is not an embedded file (not supported)" | The audio is a link (for example to a video), not a file inside the `.gp` file. This is not supported. |
| "The audio track needs a license (the trial has ended)" | The audio track is a license feature once the trial is over ([Licence, trial and purchase](license.md)). |
| "This file has no audio track" | The `.gp` file contains no audio. |
| "The audio of this file's audio track is not embedded in it" | The audio is only linked from the file. Embed the audio in the `.gp` file in the program that made it, and save it again. |

Also check that **Audio track** is switched on and its volume is up ([details](audio-track.md)).

## The installer says the plug-in is in use

A DAW that has loaded TabScoreSync is still running. Close it, then click **Back** and **Next** in the
installer.

## Windows warns about the installer

The installer is not code-signed yet. See [Installing](install.md#the-installer-is-not-code-signed-yet).

## Diagnostic log (for support)

Available from version 1.0.1, in the plug-in (VST3 and AU) only. It is off by default. Turn it on only when support
asks you for a log: it writes a text file that shows what the DAW sent to TabScoreSync and what TabScoreSync showed.

**Turn it on**

1. Create an **empty** file named `diagnostic-log.txt` in this folder (create the folder if it is not there):
   - Windows: `%LOCALAPPDATA%\TabScoreSync\` (paste it into the File Explorer address bar)
   - macOS: `~/Library/Application Support/TabScoreSync/`
2. Insert TabScoreSync on a track again, or reopen the project. TabScoreSync looks for the file once, when the plug-in
   is created, so a plug-in that is already open is not affected.
3. Open the **Info** panel. When the log is on, it shows a line **Diagnostic log: ON ...**.
4. Do in the DAW what support asked you to do (for example, play the song from the start).

**Where the logs go**

- Windows: `%LOCALAPPDATA%\TabScoreSync\diag\`
- macOS: `~/Library/Logs/TabScoreSync/`

Each plug-in instance writes its own file, `tss-<date>-<time>-<DAW>-<id>.log`. The file is created when the first
audio block arrives (or when the plug-in window is open and shows its first status). When a new log is created,
TabScoreSync deletes older ones: it keeps the newest 20 logs. Logs changed in the last 10 minutes are also kept, even
if there are more than 20, so a log that another instance is still writing is normally not deleted. A file stops growing at 100 MB. A log
is not started, or stops, when less than 2 GB of the disk is free.

The **Info** panel shows the state of the log:

- **ON (waiting for audio)**: no file yet. It is created when audio arrives or when the window shows its first status.
- **ON (writing)**: the log is being written.
- **ON (stopped: low-disk)**: less than 2 GB of the disk is free.
- **ON (stopped: file-cap)**: the file reached 100 MB.
- **ON (stopped: name-collision)** or **write-error**: the file could not be created or written.
- **ON (stopped: create-failed)**: the log folder could not be created, or it is a link (a symbolic link or a
  junction) to another folder, which TabScoreSync does not use.

**What is written**

- For each audio block, what the DAW sent to the plug-in: the playhead position, tempo, time signature, whether it is
  playing or looping, the block size and the sample rate.
- What TabScoreSync showed: its status, and the bar and beat of the cursor.
- Changes of settings (anchor, Expand repeats, Offset, Follow), the settings restored with the project (also zoom,
  paper color and the number of shown tracks), and when a score was loaded, with the result or the kind of error.
- The license state (licensed, trial with the days left, or limited), but never the license key.
- For a score: the number of bars and a 12-character fingerprint of the file contents. Two files with the same
  fingerprint are the same file, so support can tell whether you and the maker have the same file. The fingerprint
  does not show the song, but anyone who has the same file can compute the same fingerprint.
- The DAW's name and version, the TabScoreSync version and build, and the name of the operating system.

**What is not written**: file names and paths, song or track titles, any text from the score, the license key, your
email address, and the name of your computer or user account.

**The log is never sent anywhere.** TabScoreSync only writes the file on your computer. If you choose to share it,
send the file yourself (see [Getting help](support.md)). You can open it in a text editor first.

**Turn it off**: delete `diagnostic-log.txt`, then insert the plug-in again or reopen the project. You can delete the
log files at any time. Please turn the log off when you are done: it writes continuously while the DAW plays.

The diagnostic log is not available in the standalone app. It is also not available in AU hosts that run plug-ins in a
sandbox (GarageBand and Logic): there, the plug-in cannot see the folders above.

## Still stuck?

See [Getting help](support.md).
