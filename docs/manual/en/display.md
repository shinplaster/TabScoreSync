# Viewing the score

[Back to contents](index.md)

<!-- TODO(screenshot): the toolbar with its controls labelled -->

## The toolbar

Most buttons of the toolbar show an icon; hover over a button to see what it does. In the top row, from the
left:

- **Open** (the folder icon): open a `.gp` file. You can also drag a `.gp` file onto the window.
- The **track** button: the tracks to show (see [Tracks](#tracks)).
- The two **notation** buttons: tablature (the "TAB" icon) and standard notation (the treble clef icon).
- **Zoom out** and **zoom in** (the **−** and **+** icons), with the zoom percentage between them.
- **Page** and **Row** view (the two layout icons; see [Layout](#layout-page-or-row)).
- **Scroll**: **Page** or **Smooth** (two icons after the word Scroll; see
  [Scrolling](#scrolling-page-or-smooth)).
- At the right end: **Info** (the "i" icon), and in the standalone app **Practice** (a gauge icon and the
  word Practice) left of it.

The second row holds the transport and the practice controls in the standalone app
([details](standalone.md)). In the plug-in it starts with three buttons with icons, **Expand repeats**,
**Follow** (a pin and an arrow; [details](sync.md#pausing-the-follow)) and **Embed score in project** (an
arrow into a box; [details](embed.md)), followed by the anchor (**Set bar 1**, the **DAW bar** field and
the check mark that applies it) and the offset ([details](sync.md)). These toggles are blue while on. Both
versions have the **Expand repeats** button (the icon of two repeat signs, |: :|; blue
while on; see [Expand repeats](sync.md#repeats-expand-repeats)), and the **dark score** button (the moon
icon) at the right end of the second row.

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

- Tick the tracks to show. Several tracks are shown one above the other, in the order of the score.
- Set the notation of each track (tablature, standard notation or both).
- **Show only this track** switches back to a single track.
- Tracks that TabScoreSync cannot draw are greyed out and marked "(not supported)".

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
(size limit)".

## The Info panel

Click **Info** (the "i" button at the right end of the toolbar) to show the diagnostics: the score and file,
the playhead position in the DAW and in the score, the DAW's tempo and time signature, the anchor and the
offset, the host, and the plug-in version and build. **Copy diagnostics** copies them for a support request
(see [Getting help](support.md)), and **About** shows the TabScoreSync icon, the version, the licence and
the third-party software. When the window is short, the text of the About box scrolls (with the mouse
wheel, and in the standalone app also with the arrow keys, PageUp, PageDown, Home and End). **Close**, a
click outside the box, or (in the standalone app) Escape closes it.
