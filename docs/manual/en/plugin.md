# The plug-in

[Back to contents](index.md)

As a VST® 3 plug-in, TabScoreSync shows a Guitar Pro 7/8 score (`.gp` file) inside your DAW and follows the
DAW's transport: the cursor moves bar by bar and beat by beat with the host's playback position and tempo.
The plug-in only shows the score. It makes no sound and passes audio through untouched. (The metronome and
the audio track that is embedded in a `.gp` file belong to the [standalone app](standalone.md); the plug-in
plays neither.)

## How it works

TabScoreSync does not listen to the audio. It reads the position of the DAW's playhead in bars and beats
(not in seconds), and shows the matching bar and beat of the score. So the score follows tempo changes
that are in the DAW project, and loops and jumps of the playhead, as long as the DAW's bars line up with
the bars of the song. You tell TabScoreSync on which DAW bar the score starts (the *anchor*), and it does
the rest.

## The pages of this section

1. [Setting up your DAW](daws.md): which track to insert it on, the hosts that have been tested, and what to
   do when the cursor stops on a silent track.
2. [Following the DAW](sync.md): the anchor (where the score starts), pickup bars, repeats, the display
   offset, pausing the follow.
3. [Embedding the score in the project](embed.md): the score is saved inside the DAW project, so the project
   opens on another computer too.

To get going in a few steps, see the plug-in part of the [Quick start](quick-start.md#as-a-daw-plug-in).

## Good to know

- How a score is shown (the toolbar, the tracks, tablature or standard notation, zoom, the dark score) is the
  same in the plug-in and the standalone app: [Viewing the score](display.md). The second row of the toolbar of
  the plug-in holds its own controls (Follow, Embed score in project, the anchor and the offset).
- Clicking the score or the buttons of the plug-in does not take the keyboard focus, so the DAW's shortcuts (for
  example the space bar for play and stop) keep working. Only the number fields (DAW bar, Offset) take the
  keyboard while you type in them ([Setting up your DAW](daws.md#keyboard-shortcuts-of-the-daw)..
- After the 14-day trial, the cursor follows the first 32 bars played of each song; see
  [Licence, trial and purchase](license.md#the-trial).
- The plug-in saves its settings in the DAW project, for example the anchor, the offset and the zoom.
