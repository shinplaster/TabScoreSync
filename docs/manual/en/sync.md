# Following the DAW

[Back to contents](index.md)

This page is about the plug-in: how it follows the DAW, where the score starts, repeats, the display offset.
The status bar, which both versions have, is described in [Viewing the score](display.md#the-status-bar).

## How TabScoreSync follows the DAW

TabScoreSync reads the DAW's playhead position in quarter notes (bars and beats), not in seconds, and
shows the matching bar and beat of the score. This means:

- **The DAW's tempo decides the speed.** TabScoreSync does not change the DAW's tempo. Set the
  project's tempo, tempo changes and time signature to those of the song, so that the DAW's bars line
  up with the song's bars.
- Tempo changes, loops and jumps of the DAW's playhead are followed exactly, because the position is
  counted in bars and beats.
- **Repeats, alternate endings and jumps in the score** (repeat signs, 1st/2nd endings, D.C., D.S.,
  To Coda, Fine) are expanded in the score's playback order, so a song with a repeated chorus spans the
  expanded number of DAW bars.

If the DAW's time signature and the score's time signature give bars of different lengths, the status
bar shows a warning such as "Time signature: DAW 3/4, score 4/4". (6/8 against 3/4, or 2/2 against
4/4, have the same bar length and are not warned about.)

## The anchor: where the score starts

The anchor tells TabScoreSync which DAW bar is bar 1 of the score: "score bar 1 = DAW bar N".

- Type the DAW bar number into the **DAW bar** field and press Enter (or click **Apply**, the check mark
  next to the field). The bar number is converted with the DAW's current time signature.
- Or move the DAW's playhead into the bar where the song starts and click **Set bar 1** (the button with
  a flag and "1"; it makes the bar where the DAW's playhead is now bar 1 of the score).

TabScoreSync always counts the bar at the very start of the DAW's timeline as bar 1. If the DAW is set
to number its bars differently (for example *Project start measure* in REAPER's project settings), the
numbers on the DAW's ruler differ from TabScoreSync's, because the plug-in cannot see that setting. In
that case use **Set bar 1**, or add the difference yourself (with REAPER counting from 0, type the
ruler's bar number + 1). 0 and negative numbers are accepted too; they point to bars before the start of
the timeline.

The message next to the toolbar confirms the result, for example "Score bar 1 = DAW bar 5". The anchor
is saved in the DAW project.

Before the anchor bar the status bar shows "Waiting for bar 1 (before start)"; after the last bar of the
score it shows "End of score".

### Scores with a pickup bar (anacrusis)

Many songs start with a pickup: a few notes before the first full bar. TabScoreSync numbers bars as
follows:

- The pickup bar has no number (the status bar shows it as "Bar 0").
- **Bar 1 is the first full bar.**

So with the anchor "score bar 1 = DAW bar 5", the first full bar starts at DAW bar 5, and the notes of
the pickup are at the **end of DAW bar 4** — the missing beats at the start of the pickup bar are
counted as a rest. Set up the DAW project so that the pickup notes are played at the end of the bar
before the anchor bar.

<!-- TODO(diagram): pickup bar placed at the end of the DAW bar before the anchor -->

## Repeats: Expand repeats

**Expand repeats** (the button with two repeat signs, |: :|, in the second row of the toolbar; on
by default, shown blue) follows the score in its playing order, with repeats and jumps played out.

Turn it off only if your DAW project plays the bars of the score straight through, in written order and
each bar once (for example when you have written the repeats out in the arrangement of the DAW and use a
score without repeat signs). With it off, the cursor goes through the bars as they are printed.

## Display offset

The cursor can look slightly early or late compared to what you hear, for example because of the audio
output latency or a slow display. **Offset** shifts the cursor in milliseconds:

- A positive value moves the cursor **ahead** (use it when the cursor is late).
- A negative value moves it **behind** (use it when the cursor is early).
- Type a whole number (−2000 to +2000) and press Enter, or use the **−** and **+** buttons (the same icons
  as the zoom buttons; 5 ms per click, 1 ms with Shift held down).

The offset applies at once, also during playback, and is saved in the project. The standalone app has
no offset (it has no host latency to make up for).

## Pausing the follow

- **Follow** (plug-in only, the button with a pin and an arrow in the second row of the toolbar; on by
  default, shown blue): turn it off to stop the cursor and the view from following the DAW, for
  example to look at another part of the song while the DAW plays. The status bar shows "Follow
  paused". Turn it on again to jump back to the playhead.
- When you scroll the view yourself during playback, the view stops scrolling with the cursor for a
  moment, and a **Back to cursor** button appears. Click it to follow the cursor again.
- The standalone app has no **Follow** switch: its cursor always follows its own playback (see
  [The standalone app](standalone.md#transport)).
