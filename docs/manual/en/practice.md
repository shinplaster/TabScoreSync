# Practising: repeat, count-in, speed trainer

[Back to contents](index.md)

The practice features of the standalone app: repeat the whole song or a few bars, count in before you play,
and let the speed trainer raise the speed step by step. They are in the **practice panel** at the right of
the score. The plug-in has none of them (a DAW has its own loop and count-in). For the transport, the tempo
and the keys, see [The standalone app](standalone.md); for the audio track that is embedded in a `.gp` file,
see [The audio track](audio-track.md).

![The standalone app with the practice panel: bars 5–8 repeat, the speed trainer is at 70% on its third pass and the audio track plays time-stretched](../images/practice.png)

## The practice panel

**Practice** (the button with the gauge icon in the top row of the toolbar, left of **Info**) or the **P**
key shows and hides the practice panel at the right of the score. The score gets narrower while the panel is open and is laid out
again for the new width; the window keeps its size. When **Info** is open as well, the panel ends at the
top of the Info area and scrolls.

The panel has four sections: **Repeat**, **Count-in (C)**, **Speed trainer (T)** and **Audio track** (see
[The audio track](audio-track.md); the letters are the keys that switch the others on and off). Its
settings are saved and come back the next time you start the app (the progress of the speed trainer
does not: it starts again from the first speed).

## Repeat

With **Repeat** on, playing goes on from the start of the range when it reaches the end of it, without a
gap: the click (and the audio track) carry on in time. The range is either the **Whole song** or a range
of **Bars**.

- **Whole song**: from the very start of the score (with the missing beats of a pickup bar) to its end.
- **Bars**: from the first beat of the first bar of the range to the end of its last bar.

With Repeat on and a range of bars, pressing play starts at the start of the range when the cursor is outside it
(before it or after it); inside the range, playing goes on from where it is. A click on a bar while
playing moves there as usual.

The status bar shows the range and the pass, for example "Repeat bars 5–8 · Pass 3".

### Choosing a range of bars

- **Drag across bars** in the score: press on the first bar and release on the last. This also turns
  **Repeat** on. (A click without moving still jumps to the bar.)
- **Shift + click** a bar: the range runs from the start of the current range (or the bar of the cursor)
  to the bar you click. This also turns Repeat on.
- Type the first and the last bar number in the **Bars** fields of the panel (the bar numbers printed in
  the score). Choosing **Bars** before there is a range makes the bar of the cursor the range.
- **[** and **]** (or the two buttons next to the fields) make the bar of the cursor the start or the end
  of the range, and turn Repeat on.
- Drag the **markers** above the first and the last bar of the range: they snap to the bar lines.

The range is shown as a light blue band over its bars (fainter while Repeat is off).

In a score with repeats, a range starts the first time its first bar is played and ends the first time
its last bar is played after that. A range inside a repeated section therefore covers its first pass
only; to practise both passes, end the range on a bar after the repeat. Hover over **Bars** in the panel
to see which part of the playback order the range covers.

The range belongs to the score: opening another file clears it (reopening the same file keeps it).

## Count-in

Turn the count-in on with the button with the crossed drum sticks on the toolbar, the **Count-in** check
box of the practice panel, or the **C** key (all three switch the same setting). The number of bars and
**Before every pass** are set in the panel. With the count-in on, the app counts in before playing every
time you start playback:

- It clicks **Bars** bars (1–8; the menu offers 1, 2 and 4) in the time signature and at the tempo of the
  bar where playing starts (a 6/8 bar counts six eighth notes), at the current speed.
- If you paused in the middle of a bar, playing goes back to the start of that bar first.
- The count-in clicks even when the metronome is off, at the click volume.
- The cursor waits at the start of the bar. A big countdown appears over the score, and the status bar
  shows, for example, "Count-in 3 of 4 · Bar 5".
- Press **Space** during the count-in to cancel it.
- At the start of a score with a pickup bar, the count-in goes on through the missing beats of the pickup
  bar (for a one-beat pickup in 4/4: "1 2 3 4 / 1 2 3", then the pickup).
- A click on a bar while playing does not count in.

With **Before every pass** on, the app counts in again each time Repeat goes back to the start of the
range (at the speed of the next pass when the speed trainer is on).

![The count-in before bar 5](../images/count-in.png)

## Speed trainer

The speed trainer repeats the range and raises the speed step by step. Turn it on in the practice panel or
with the **T** key. Turning it on turns **Repeat** on; turning Repeat off stops it.

- **From** and **to**: the speed of the first pass and the highest speed (10–200%).
- **Step** and **every**: how much the speed rises (1–10%) and after how many passes (1–99; 1 by default).
  If **From** is higher than **to**, the two are swapped: the trainer only raises the speed.
- **At the end**: **Keep** goes on repeating at the highest speed; **Stop** stops after one pass at the
  highest speed (press play to start again from the first speed).

The speed changes exactly when playing goes back to the start of the range. While the trainer runs, the
**x** field of the toolbar only shows the speed (with a blue frame); when it stops, the speed you had
before comes back. The panel shows the progress ("Pass 3 · 70%" and one segment per speed), and
**Restart** starts again from the first speed. Changing the settings while playing starts again from the
first speed at the next pass; pausing and **Home** do not.
