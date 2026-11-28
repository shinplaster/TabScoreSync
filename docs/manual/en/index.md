<img src="../../../resources/vst/VST_Compatible_Logo_Steinberg.svg" alt="VST Compatible" width="80" height="51" align="right">

# TabScoreSync user manual

TabScoreSync shows a Guitar Pro 7/8 score (`.gp` file) inside your DAW and follows the DAW's transport:
the cursor moves bar by bar and beat by beat with the host's playback position and tempo, including tempo
changes, repeats, alternate endings and jumps (D.S., D.C., Coda, Fine).

TabScoreSync is a viewer. The plug-in makes no sound and passes audio through untouched. (The standalone
app, made for practising, plays a metronome click and the audio track embedded in a `.gp` file; the plug-in
plays neither.)

*This manual is also available in [Japanese (日本語)](../ja/index.md).*

## Contents

1. [Installing and uninstalling](install.md)
2. [Quick start](quick-start.md)
3. [Following the DAW (anchor, pickup bars, offset)](sync.md)
4. [Setting up your DAW](daws.md)
5. [Viewing the score](display.md)
6. [Embedding the score in the project](embed.md)
7. [The standalone app (practising, the audio track)](standalone.md)
8. [Troubleshooting](troubleshooting.md)
9. [Getting help](support.md)
10. [Licence, trial and purchase](license.md)
11. [Release notes](release-notes.md)

## What you need

- Windows 10 or Windows 11, 64-bit
- A DAW (host) that loads VST® 3 plug-ins. See [Setting up your DAW](daws.md) for the hosts that have
  been tested
- Scores in the `.gp` format of Guitar Pro 7 or 8. Older formats (`.gpx` of Guitar Pro 6, `.gp5`,
  `.gp4` and earlier) are not supported; open them in Guitar Pro 7/8 and save them as `.gp`

A macOS version (VST3 and Audio Unit) is planned for a later release.

## How it works, in one paragraph

TabScoreSync does not listen to the audio. It reads the position of the DAW's playhead in bars and beats
(not in seconds), and shows the matching bar and beat of the score. So the score follows tempo changes
that are in the DAW project, and loops and jumps of the playhead, as long as the DAW's bars line up with
the bars of the song. You tell TabScoreSync on which DAW bar the score starts (the *anchor*), and it does
the rest.

---

Guitar Pro is a trademark of Arobas Music. TabScoreSync is not affiliated with or endorsed by Arobas
Music. VST® is a registered trademark of Steinberg Media Technologies GmbH.
