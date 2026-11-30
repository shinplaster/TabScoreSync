# Embedding the score in the project

[Back to contents](index.md)

When you open a score in the plug-in, TabScoreSync puts a copy of it into the DAW project. The project
also remembers the **path** of the `.gp` file. When you open the project again, TabScoreSync opens the file
from that path (so your latest edits in Guitar Pro appear). If the file has been moved or deleted, or you
open the project on another computer, TabScoreSync shows the embedded copy instead. Without a copy, the
score would be missing.

## Embed score in project

**Embed score in project** (the button with an arrow into a box in the second row of the toolbar; blue
while on) is **on from the start**:

- Every score you open is copied into the project; saving the project then stores that copy.
- When the project is opened again, TabScoreSync uses the embedded copy if the file is not found at its
  path, or cannot be read.
- The copy makes the project file larger by about the size of the `.gp` file.
- A `.gp` file larger than 64 MiB is not embedded: only its path is saved, and the status bar says "The
  score file is larger than 64 MiB and is not saved in the project."

If you do not want the score inside the project (to keep the project file small, or so that the project
does not carry the score), turn the button off. The project then saves only the path of the file. Turning
it on again copies the score that is shown now into the project.

Embedding is also useful with hosts that run plug-ins in a sandbox and cannot open files by their saved
path (for example GarageBand and Logic on macOS).

## When the project opens again

When the file is found at its path, TabScoreSync shows the file. The status bar can then tell you one of
these (a message in the right part):

- **The file has changed.** "The score file … has changed since the project was saved." The embedded copy is
  not replaced on its own. Click **Save in project** to replace the embedded copy with the file that is
  shown now, then save the project.
- **There is no copy yet.** "… is not saved in the project yet." The project remembers the path but
  has no copy of the score. Click **Save in project** to put the file into the project, then save the
  project.
- **The file is not found, or cannot be read.** "Score file not found: …. Showing the copy saved in the
  project." or "Could not open … (…). Showing the copy saved in the project." The embedded copy is shown.
  To use the file again, open it from its new place.

**Save in project** appears only for a file that was loaded when the project was opened (or with **Load
from network**), with **Embed score in project** on. A file that you open yourself is copied into the project at once.

## Files on a network location

For your safety, TabScoreSync does not open a saved path on a network location (a network drive or a
`\\server\share` path) by itself when a project is opened. If a project points to such a file, a
**Load from network** button appears: click it to open the file.

## Moving projects between computers

Paths inside your user folder are saved relative to it (for example `~/Music/song.gp`), so a project
finds the file on another computer when it is in the same place in that user's folder. For anything
else, keep **Embed score in project** on.
