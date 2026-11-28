# Embedding the score in the project

[Back to contents](index.md)

Normally the DAW project remembers the **path** of the `.gp` file. When you open the project again,
TabScoreSync opens the file from that path. If the file has been moved or deleted, or you open the
project on another computer, the score is missing.

## Embed score in project

Turn on **Embed score in project** (the button with an arrow into a box in the second row of the toolbar;
blue while on) to save a copy of the score inside the DAW project:

- Turning it on copies the score that is shown now into the project; saving the project then stores
  that copy.
- When the project is opened again, TabScoreSync uses the embedded copy if the file is not found at its
  path.
- The copy makes the project file larger by about the size of the `.gp` file.

This is also useful with hosts that run plug-ins in a sandbox and cannot open files by their saved path
(for example GarageBand and Logic on macOS).

## When the file has changed

When the file is found at its path, TabScoreSync shows the file (so your latest edits in Guitar Pro
appear). If it has changed since the project was saved, TabScoreSync tells you: "The score file … has
changed since the project was saved." The embedded copy is not replaced on its own. Click **Save in
project** to replace the embedded copy with the file that is shown now, then save the project.

## Files on a network location

For your safety, TabScoreSync does not open a saved path on a network location (a network drive or a
`\\server\share` path) by itself when a project is opened. If a project points to such a file, a
**Load from network** button appears: click it to open the file.

## Moving projects between computers

Paths inside your user folder are saved relative to it (for example `~/Music/song.gp`), so a project
finds the file on another computer when it is in the same place in that user's folder. For anything
else, turn on **Embed score in project**.
