# Viewing the score

[Back to contents](index.md)

This page applies to both the plug-in and the standalone app. What is only in one of them is marked.

![The toolbar of the plug-in, with numbers for the controls listed below](../images/toolbar.png)

## The toolbar

Most buttons of the toolbar show an icon; hover over a button to see what it does. The picture shows the
toolbar of the plug-in, with its empty middle part left out. In the top row, from the left:

1. **Open** (the folder icon): open a `.gp` file. You can also drag a `.gp` file onto the window.
2. The **track** button: the tracks to show (see [Tracks](#tracks)).
3. The two **notation** buttons: tablature (the "TAB" icon) and standard notation (the treble clef icon).
4. **Zoom out** and **zoom in** (the **−** and **+** icons), with the zoom percentage between them.
5. **Page** and **Row** view (the two layout icons; see [Layout](#layout-page-or-row)).
6. **Scroll**: **Page** or **Smooth** (two icons after the word Scroll; see
   [Scrolling](#scrolling-page-or-smooth)).
7. At the right end: **Info** (the "i" icon). In the standalone app, **Practice** (a gauge icon and the
   word Practice) is left of it.

The second row holds the transport and the practice controls in the standalone app
([details](standalone.md), [practising](practice.md)). In the plug-in it holds, from the left:

8. **Expand repeats** (the icon of two repeat signs, |: :|; see
   [Expand repeats](sync.md#repeats-expand-repeats)). The standalone app has it too.
9. **Follow** (a pin and an arrow; [details](sync.md#pausing-the-follow)).
10. **Embed score in project** (an arrow into a box; [details](embed.md)).
11. **Set bar 1** (a flag and "1"): the bar where the DAW's playhead is now becomes bar 1 of the score.
12. The **DAW bar** field and the check mark that applies it: type the DAW bar where bar 1 of the score
    starts. 11 and 12 set the anchor ([details](sync.md#the-anchor-where-the-score-starts)).
13. **Offset**, in milliseconds, with its **−** and **+** buttons ([details](sync.md#display-offset)).
14. **Dark score** (the moon icon) at the right end ([details](#dark-score)). The standalone app has it
    too.

The toggles (Expand repeats, Follow, Embed score in project) are blue while on.

## Notation: tablature, standard notation or both

The two notation buttons in the toolbar switch the tablature and the standard notation of the shown
track on and off; with both on, the standard notation is drawn above the tablature. A track without
strings (for example a piano) is always shown in standard notation, and drums in drum notation.

When several tracks are shown, the notation is set per track in the track list, which has the same two
buttons on each track. While the shown tracks differ, the toolbar buttons are outlined and their tooltip
says "Mixed".

## Layout: Page or Row

- **Page** (the first of the two layout icons): the systems are wrapped to the width of the window, and
  the view scrolls vertically.
- **Row** (the second): all bars in one line, scrolled horizontally. **Pin header** keeps the clef or TAB
  sign, the tuning and the capo at the left edge while the bars scroll by.

## Scrolling: Page or Smooth

- **Page** (the first icon after Scroll: two screens and an arrow that jumps between them): when the cursor
  reaches the bottom (or right edge) of the view, the view turns a screen, so that the cursor's line is at
  the top. The music you are about to play stays still while you read it.
- **Smooth** (the second icon: a cursor that stays in the middle while the score moves by): the view scrolls
  continuously and keeps the cursor's line near the middle.

## Zoom

Use the **zoom out** and **zoom in** buttons (**−** and **+**), choose a value from the zoom menu (the
percentage between them), or hold **Ctrl** and turn the mouse wheel over the score.

## Dark score

The moon button at the right end of the second toolbar row switches the score to dark paper: light notes
and lines on a dark background, easier on the eyes in a dark room. The cursor, the playing bar and the
range of bars get brighter colours to match. Only the score changes; the toolbar and the panels look the
same. In the standalone app the **D** key switches it too.

The setting is saved: in the plug-in with the DAW project (like the zoom), in the standalone app for the
next start. The score is light by default.

## Tracks

Click the track button (it shows the name of the track, for example "Track: Guitar") to open the track
list:

- Click the **name** of a track to show only that track; the list closes.
- Tick the check boxes to show several tracks. They are shown one above the other, in the order of the
  score. Up to 8 tracks can be shown at once: when 8 are ticked, the other rows are dimmed and say "(up to 8
  tracks)"; clicking their names does nothing then. The last track that is shown cannot be unticked.
- Set the notation of each track (tablature, standard notation or both).
- Tracks that TabScoreSync cannot draw are greyed out and marked "(not supported yet)" (on the track
  button itself: "(not supported)").

A piano part with two staves is shown as a grand staff (two staves joined by a brace). Drum tracks are
shown in standard drum notation with the appropriate noteheads and staff positions.

## What is drawn

TabScoreSync renders the score with its notation and markings, including:

- notes, rests, rhythms, tuplets, ties, beams and grace notes
- key and time signatures, clefs, tuning and capo
- repeat signs, 1st/2nd endings, D.C./D.S./Coda/Segno/Fine, simile marks, double bar lines
- tempo marks, triplet feel, dynamics, hairpins, ottava lines
- playing techniques: bends, slides, hammer-ons and pull-offs, harmonics, vibrato, whammy bar, trills,
  palm muting, let ring, tapping, staccato, accents and many more

Not drawn yet (planned for later versions): chord names and chord diagrams, lyrics, slurs, fingering,
barre marks, and some rarer marks. See [Release notes](release-notes.md) for the current list.

Very dense bars (thousands of notes or marks) are shortened to keep TabScoreSync responsive; the status
bar then says "Dense bars were cut short (size limit)" or "Some marks of very dense bars were left out
(size limit)". When a score is too large to be drawn whole, the status bar says "Only bars 1-N of M are
shown (size limit)": the bars after bar N are not drawn. If the computer runs out of memory while the page is
laid out again, it says "Layout failed (out of memory); showing the previous page": the last page that
worked stays on screen. Show fewer tracks or close other programs.

## The status bar

The left part of the status bar shows where the playhead is in the score: **Bar** (the printed bar number;
a pickup bar is "Bar 0"), **Beat**, **Pass** (the time through a repeat) and **Entry** (the place in the
playing order, for example "Entry 5 / 40"; a bar that a repeat plays again has an entry of its own). The
standalone app also shows the current tempo here. The thin line along the top edge of the status bar shows
how far the current bar has gone. The middle shows the status (below), and the right part the title of the
score, or a notice or an error.

### Status messages

| Message | Meaning |
|---|---|
| Following | The cursor follows the DAW. |
| Waiting for bar 1 (before start) | The playhead is before the anchor bar. |
| End of score | The playhead is after the last bar of the score. |
| Follow paused | **Follow** is turned off (plug-in only). |
| No host transport | The DAW gives no playhead position (yet). Start playback once, or see [Troubleshooting](troubleshooting.md). |
| Host is not processing audio | The DAW has stopped running the plug-in, so TabScoreSync gets no position. This happens in some DAWs on a stopped or silent track: see [Setting up your DAW](daws.md#the-cursor-stops-on-a-silent-track). |
| No score | No score is open. |
| Loading… | The score is being read. (While the page is being laid out, the score area itself says "Laying out…".) |
| Time signature: DAW x/y, score x/y | The bar lengths of the DAW and the score differ at the playhead. |

In the plug-in, the right part of the status bar can also say **No audio from the host: add a clip or turn on
input monitoring**. It appears when the editor has been open for about 2 seconds and the DAW has not run the
plug-in yet, so no playhead position ever arrives and the cursor cannot move. Add an audio clip to the track
or turn on input monitoring for it ([Setting up your DAW](daws.md#the-cursor-stops-on-a-silent-track));
hover over the message for the same advice. It goes away as soon as the DAW starts running the plug-in.

## The Info panel

Click **Info** (the "i" button at the right end of the toolbar) to show the diagnostics: the score and file,
the playhead position in the DAW and in the score, the DAW's tempo and time signature, the anchor and the
offset, the host, and the plug-in version and build. **Copy diagnostics** copies them for a support request
(see [Getting help](support.md)), **License** opens the licence and trial screen (see
[Licence, trial and purchase](license.md)), and **About** shows the TabScoreSync icon, the version, the licence and
the third-party software. When the window is short, the text of the About box scrolls (with the mouse
wheel, and in the standalone app also with the arrow keys, PageUp, PageDown, Home and End). **Close**, a
click outside the box, or (in the standalone app) Escape closes it.
