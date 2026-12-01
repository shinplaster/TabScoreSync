# Quick start

[Back to contents](index.md)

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
