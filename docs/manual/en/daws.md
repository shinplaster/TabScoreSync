# Setting up your DAW

[Back to contents](index.md)

This page is about the plug-in. The standalone app needs no DAW ([The standalone app](standalone.md)).

<!-- TODO(release prep B): fill in the tested hosts, their versions and the per-host notes from the DAW
     verification. Only hosts that were actually tested are listed as supported. -->

## Tested hosts

| Host | Status | Notes |
|---|---|---|
| Cakewalk Sonar | Tested | See below |
| Universal Audio LUNA | Tested | Turn on Input Monitoring on the track (see below) |
| *(other hosts)* | *to be added after testing* | |

If your DAW is not listed, it may still work: TabScoreSync uses only the standard VST3 transport
information. Please tell us how it goes (see [Getting help](support.md)).

## General tips for every DAW

### Which track to use

Insert TabScoreSync as an insert effect on an **audio track that plays or records audio**, for
example the guitar track you record on. The plug-in passes the audio through untouched, so it does not
change the sound.

### The cursor stops on a silent track

To save processing power, some DAWs stop running the plug-ins of a track that has no audio to play: an
empty track, a muted track, or any track while the transport is stopped. TabScoreSync then gets no
playhead position, and the status bar shows "Host is not processing audio" (or, if the DAW has not run
the plug-in at all yet, "No audio from the host: add a clip or turn on input monitoring"). To avoid this:

- Insert TabScoreSync on a track that has audio clips or a live input.
- Turn on **input monitoring** for that track (the DAW then keeps running the plug-ins). Note that you
  then hear the input of the track (for example a microphone), so turn the input down or use a
  guitar input.
- Look in the DAW's preferences for an option that keeps plug-ins running when the transport is
  stopped or when a track is silent.

### The plug-in does not show up

- TabScoreSync is a 64-bit VST3 plug-in in `C:\Program Files\Common Files\VST3`. Make sure that the
  DAW scans this folder (it is the standard VST3 folder) and rescan the plug-ins.
- TabScoreSync is listed as an audio effect in the VST3 category "Fx | Tools", under the maker name
  **Shin-plaster**.

### Keyboard shortcuts of the DAW

TabScoreSync does not take the keyboard focus when you click its window, so the DAW's shortcuts (for
example the space bar for play and stop) keep working. Only the number fields (DAW bar, Offset) take
the keyboard while you type in them; press Enter or Esc to give it back.

## Cakewalk Sonar

<!-- TODO(release prep B): confirm the steps and add screenshots. -->

1. Insert TabScoreSync in the FX rack of an audio track (right-click the FX rack > Insert Audio FX >
   VST3 > Shin-plaster > TabScoreSync).
2. Open a `.gp` file, set the anchor (see [Following the DAW](sync.md)), and press play.

## Universal Audio LUNA

1. Insert TabScoreSync as an insert effect on an audio track.
2. Turn on **Input Monitoring** for that track (LUNA otherwise stops running plug-ins on silent tracks;
   turning on Input Monitoring lets TabScoreSync follow playback).
3. Open a `.gp` file, set the anchor (see [Following the DAW](sync.md)), and press play.

## Other hosts

*To be written after the DAW verification of release 1.0.0.*
