<img src="../../../resources/vst/VST_Compatible_Logo_Steinberg.svg" alt="VST Compatible" width="80" height="51" align="right">

# TabScoreSync user manual

TabScoreSync shows a Guitar Pro 7/8 score (`.gp` file) as tablature and standard notation, and you can use
it in two ways:

- **As a DAW plug-in** (VST® 3): the score is shown inside your DAW, and the cursor moves bar by bar and beat by
  beat with the host's playback position and tempo, including tempo changes, repeats, alternate endings and
  jumps (D.S., D.C., Coda, Fine). The plug-in makes no sound and passes audio through untouched.
- **As a standalone app**: made for practising without a DAW. It has its own transport; repeat a few bars,
  count in, raise the speed step by step, and play along with a metronome click or with the audio track
  embedded in the `.gp` file.

The installer installs both. Pick the way you want to use it in the [Quick start](quick-start.md).

*This manual is also available in [Japanese (日本語)](../ja/index.md).*

## Contents

**Getting started**

- [Installing and uninstalling](install.md)
- [Quick start](quick-start.md) (as a plug-in and as a standalone app)

**Use as a DAW plug-in**

- [The plug-in](plugin.md)
- [Setting up your DAW](daws.md)
- [Following the DAW (anchor, pickup bars, offset)](sync.md)
- [Embedding the score in the project](embed.md)

**Use as a standalone app**

- [The standalone app](standalone.md) (the window, the transport, the tempo, the metronome, the keys, the audio settings)
- [Practising: repeat, count-in, speed trainer](practice.md)
- [The audio track](audio-track.md)

**Both versions**

- [Viewing the score](display.md) (the toolbar, tracks, zoom, the status bar)
- [Troubleshooting](troubleshooting.md)
- [Getting help](support.md)
- [Licence, trial and purchase](license.md)
- [Release notes](release-notes.md)

## What you need

- Windows 10 or Windows 11, 64-bit
- To use the plug-in: a DAW (host) that loads VST® 3 plug-ins. See [Setting up your DAW](daws.md) for the hosts
  that have been tested. The standalone app needs no DAW
- Scores in the `.gp` format of Guitar Pro 7 or 8. Older formats (`.gpx` of Guitar Pro 6, `.gp5`,
  `.gp4` and earlier) are not supported; open them in Guitar Pro 7/8 and save them as `.gp`

A macOS version (VST3 and Audio Unit) is planned for a later release.

## How the plug-in follows the DAW, in one paragraph

TabScoreSync does not listen to the audio. It reads the position of the DAW's playhead in bars and beats
(not in seconds), and shows the matching bar and beat of the score. So the score follows tempo changes
that are in the DAW project, and loops and jumps of the playhead, as long as the DAW's bars line up with
the bars of the song. You tell TabScoreSync on which DAW bar the score starts (the *anchor*), and it does
the rest. The standalone app needs none of this: it plays the score on its own.

---

Guitar Pro is a trademark of Arobas Music. TabScoreSync is not affiliated with or endorsed by Arobas
Music. VST® is a registered trademark of Steinberg Media Technologies GmbH.
