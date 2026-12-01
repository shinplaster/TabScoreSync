# Quick start

[Back to contents](index.md)

TabScoreSync works as a plug-in inside your DAW and as a standalone app. The installer installs both; read the
part you need:

- [As a DAW plug-in](#as-a-daw-plug-in): the score follows your DAW.
- [As a standalone app](#as-a-standalone-app): practise without a DAW.

## As a DAW plug-in

1. **Set up the song in your DAW.** Set the project's tempo and time signature to those of the song
   (and its tempo changes, if any). TabScoreSync follows the DAW's bars and beats, so the DAW's bars
   must line up with the song.
2. **Insert TabScoreSync** as an effect on a track, for example the track you record on. It passes the
   audio through untouched. See [Setting up your DAW](daws.md) for the best track to use in your DAW.
3. **Open a score**: click **Open** (the folder icon at the left of the toolbar) and choose a `.gp` file, or drag a `.gp` file onto the
   TabScoreSync window.
4. **Set the anchor**: type the DAW bar where bar 1 of the score starts into the **DAW bar** field and
   press Enter. (Or move the DAW's playhead to that bar and click **Set bar 1**.)
5. **Press play in the DAW.** The cursor follows the playback, and the view scrolls with it.

![The plug-in window in a DAW: the toolbar, a score with a guitar and a bass track, and the cursor on bar 3 during playback](../images/plugin-window.png)

Next steps:

- Is the cursor a little early or late? Adjust the **Offset** (see [Following the DAW](sync.md#display-offset)).
- Choose tablature, standard notation or both, and the tracks to show: [Viewing the score](display.md).
- The score is saved inside the project, so the project also opens on another computer without the `.gp`
  file (**Embed score in project** is on from the start). To keep the score out of the project, turn it
  off: [Embedding the score](embed.md).
- The cursor does not move? See [Troubleshooting](troubleshooting.md).

All about the plug-in: [The plug-in](plugin.md).

## As a standalone app

1. **Start TabScoreSync** from the Windows Start menu (`TabScoreSync.exe`). It needs no DAW.
2. **Open a score**: click **Open** (the folder icon at the left of the toolbar) and choose a `.gp` file, or drag
   a `.gp` file onto the window.
3. **Press play**: the play button or the **Space** bar. The cursor follows the playback, and the view scrolls
   with it. Click a bar to jump to it. Turn the click on with the metronome button in the second row of the toolbar.
4. **Repeat a few bars**: drag across the bars in the score (press on the first bar, release on the last).
   Playing now goes round the bars you chose, without a gap. The **L** key turns Repeat off and on.
5. **Slow it down**: set the speed in the **x** field (10–200%), or turn on the speed trainer in the practice
   panel (**P**) to raise the speed step by step. The **C** key turns on a count-in before you play.

![The standalone app with the practice panel: bars 5–8 repeat, the speed trainer is at 70% on its third pass and the audio track plays time-stretched](../images/practice.png)

Next steps:

- All the practice features, with the practice panel: [Practising](practice.md).
- A `.gp` file with an embedded audio track plays it along with the score: [The audio track](audio-track.md).
- The transport, the tempo, the metronome, the keys and the audio device: [The standalone app](standalone.md).
- Sound late or crackling? See [Troubleshooting](troubleshooting.md#the-standalone-app-sounds-late-or-crackles).

The practice features are free for 14 days; after that they need a license
([Licence, trial and purchase](license.md#the-trial)).
