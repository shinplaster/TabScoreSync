# Licence, trial and purchase

[Back to contents](index.md)

## Trial and purchase

### The trial

The installer on the download page is the full product. For **14 days from the first time you open
TabScoreSync** (the plug-in window or the standalone app) every feature works. The status bar shows the days
that are left ("Trial: 12 days left").

After the trial, TabScoreSync continues to work with the following limitations:

- Scores open and display as before.
- The cursor follows the DAW only through the **first 32 bars played of each song**, counted in playback order:
  a bar that a repeat, a D.S. or a D.C. plays again counts again (with **Expand repeats** on, this is the "Entry"
  number in the status bar; a pickup bar does not count). When playback reaches the 33rd bar played, the cursor stops
  at the end of the 32nd and a notice appears over the score, with **Buy...** and **Enter license...**. The rest of
  the song is not followed, even where a repeat or a D.S. goes back to an earlier bar.
- In the standalone app, playback and the metronome stop at the end of the 32nd bar played, and the practice features
  stop: repeat, ranges of bars, the count-in, the speed trainer, the audio track and the practice panel. Your
  practice settings are kept and work again once a license is activated (see
  [The standalone app](standalone.md#the-trial)).
- Your DAW projects are not affected: the license state is never saved in a project, so a project opens the same
  with or without a license, and sharing a project shares no license.

If the 14 days end while TabScoreSync is open, the limits apply within half a minute; you do not have to restart it.

During the trial (and while the clock message below is shown) TabScoreSync sends a short check to the license server each time it starts (only an anonymous
identifier of the computer, see "Privacy" below); if there is no internet connection it simply works offline.

### Buying

Buy TabScoreSync from the product site (**Buy...** in the app opens it):

- **Polar** (card, Apple Pay, Google Pay; USD, EUR or JPY). You get a **license key** at once, on the confirmation
  page and by email (Polar's emails are in English). It looks like `TSS-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX`.
- **BOOTH** (for buyers in Japan, in yen). BOOTH sells an activation for TabScoreSync. After the purchase you
  activate with your **BOOTH order number** (注文番号); orders are registered with the license server usually within
  24 hours of the purchase. If you need it sooner, send the maker a BOOTH message (from your order page) and you receive a license key.

One license can be active on **3 computers** at a time (Windows and Mac count alike).

### Activating

1. Open **License**: click the trial badge at the right end of the status bar, or **Info > License**, or
   **Enter license...** on the notice.
2. Paste the license key (Polar), the BOOTH order number, or a license key you received by hand into the field and
   click **Activate**. The computer needs an internet connection for this one step.
3. "Activated. Thank you!" – the trial badge disappears. The plug-in and the standalone app share the license, and
   both work offline from now on.

TabScoreSync checks the license with the server about once every 30 days when it can. If the server cannot be
reached nothing changes; only a refund, a blocked license or a computer that was removed from the license ends the
license on that computer.

### Moving to a new computer

- On the old computer: **License > Deactivate this computer** (click twice) frees one of the 3 places. A computer
  activated with an activation code (below) is only removed locally; ask the maker to free its place.
- If the old computer is gone: for a Polar key, remove it in the Polar customer portal (the link is in Polar's
  email); for BOOTH, send the maker a BOOTH message and the computers of your order are reset.
- Reinstalling Windows or the app, or changing disks, keeps the same computer on most PCs: activating again does not
  use another place. Replacing the motherboard makes it a new computer, and so does reinstalling Windows on the few
  PCs whose firmware reports no hardware ID.

### A computer without internet access

**License** shows a **Copy computer ID** button. Send that ID with your license key or order number to the maker
**privately** (by email to <tabscoresync@gmail.com>, or a BOOTH message for BOOTH buyers) – never post a
license key or an order number on GitHub Issues, which is public. You receive an activation code to paste into the
same field; it works offline.

### Messages

| Message (the start of the text on the screen) | What to do |
|---|---|
| Checking the license... | Shown briefly at start, while TabScoreSync reads its license records; until then the 32-bar limit and the practice lock apply, and using them shows this. Nothing to do: when it is done, the features unlock (licensed or in the trial), or the notices of the ended trial appear. If the records cannot be read within 10 seconds, the message about the license records appears instead. |
| This BOOTH order number is not registered yet. | Try again later (usually within 24 hours of the purchase). |
| This license key is not valid (or it was refunded). | Check the key for typing mistakes. A refunded key no longer works. |
| This is not a license key or a BOOTH order number. | Check what you pasted: a Polar license key or a BOOTH order number. |
| This is not an offline activation code. | You pasted a long code that the license server issued, not an activation code from the maker. Enter your license key or BOOTH order number instead; an offline activation code is the one the maker sends for a computer without internet access. |
| This key is already active on its maximum number of computers. (BOOTH: This license is already active on its maximum number of computers.) | Deactivate an old computer, or see "Moving to a new computer". |
| This license has been blocked. | The license can no longer be used. Ask the maker (see [Getting help](support.md)). |
| Could not reach the license server. | Check the internet connection and try again. Nothing was changed. |
| Too many attempts. Please try again in an hour. | Try again in an hour. |
| Too many attempts, or this license was deactivated 6 times in the last 30 days. | Shown when you deactivate. Try again later: a license can be deactivated 6 times in 30 days. |
| The computer's clock is earlier than a time TabScoreSync has already seen. | Check the date and time. If they are right (for example after the clock was too far ahead once), TabScoreSync corrects this by itself once it can reach the license server: restart it while you are online. The limited mode applies until then. |
| TabScoreSync could not read or save its license records (another program may be holding them). | Another program (a backup or security tool) may be holding them. Restart the app or the DAW. |
| The license could not be saved on this computer. | Try again. |
| The answer of the license server was not valid for this computer. / This computer has no identity that a license can be tied to. | Please report it (see [Getting help](support.md)). |

The trial records are protected by Windows (the Mac version will use the Keychain), and the license server remembers the first day of each computer:
changing the records by hand ends the trial, and deleting them does not start a new one once TabScoreSync has been
online.

### Privacy

The license server receives the license key or order number you enter and an identifier of the computer, derived
from its hardware ID for TabScoreSync only (it stays the same for the same computer; the hardware ID itself is not
sent). It stores the key and order number only in a hashed
form (plus a short masked part for display, such as `Polar ****-E304DA` or `BOOTH 1234****`), the identifier,
dates and the number of computers. It does not store IP addresses and keeps no request logs.
Polar receives the key and part of the identifier when a Polar key is activated.

### Building from source

TabScoreSync is free software (below): you may build it yourself from the source, and you may change it. The
license check is part of the source like everything else.

## Free software

TabScoreSync is free software: you can redistribute it and/or modify it under the terms of the GNU
Affero General Public License, version 3 or (at your option) any later version (AGPL-3.0-or-later).
TabScoreSync comes with ABSOLUTELY NO WARRANTY. The full licence text is installed as `LICENSE.txt`.

- The complete source code is at <https://github.com/shinplaster/TabScoreSync>. Each release is
  tagged with its version (for example `v1.0.0`), and the **About** box shows the exact commit that
  your copy was built from.
- You may build TabScoreSync yourself from the source; the README explains how.
- What you purchase is the right to activate and use the ready-built, tested installer, which also supports the author's ongoing development of the project.

## Trademarks

As an additional term under section 7(e) of the AGPLv3, no rights under trademark law are granted for
the name TabScoreSync or the TabScoreSync logo and app icon (including any lettering).
A modified version, or one that is distributed as someone else's product, must use a different name and
a different icon.

VST® is a registered trademark of Steinberg Media Technologies GmbH. ASIO® is a registered trademark of
Steinberg Media Technologies GmbH. Guitar Pro is a trademark of Arobas Music. TabScoreSync is not
affiliated with or endorsed by either company.

<!-- TODO(publishing): the VST Compatible logo (from the VST 3 SDK artwork) goes here on the published
     manual pages, as Steinberg's usage guidelines ask. -->

## Third-party software

TabScoreSync is built with JUCE (used under the AGPLv3) and contains the VST 3 SDK (MIT), Monocypher (CC0),
the Bravura music font and the Noto Sans and Noto Serif fonts (SIL Open Font License 1.1), and libraries
bundled in JUCE. The standalone app also contains Signalsmith Stretch and Signalsmith Linear (MIT), which
change the speed of the audio track without changing its pitch, and the Windows standalone app the headers
of the ASIO SDK (used under the GPLv3). The
full list with the licence texts is installed as `THIRD_PARTY_NOTICES.txt` and shown in the
**About** box.
