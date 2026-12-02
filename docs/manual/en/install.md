# Installing and uninstalling

[Back to contents](index.md)

## Install

1. **Close your DAW.** A running DAW keeps the plug-in file locked, and the installer cannot replace it.
2. Run `TabScoreSync-<version>-Windows-x64-Setup.exe`. Windows asks for administrator rights: the
   installer installs for all users of the computer.
3. The installer is in English. Choose the parts to install:
   - **VST3 plug-in** — installed to `C:\Program Files\Common Files\VST3\TabScoreSync.vst3`, the
     standard VST3 folder that every VST3 host scans
   - **Standalone app** — installed to `C:\Program Files\TabScoreSync\TabScoreSync.exe`, with a
     Start menu entry
   - The documents (licence, third-party notices, a short README) are always installed to
     `C:\Program Files\TabScoreSync\`
4. Start your DAW. If TabScoreSync does not appear in the plug-in list, let the DAW rescan its VST3
   plug-ins (see [Setting up your DAW](daws.md)).

### The installer is not code-signed yet

TabScoreSync's installer does not carry a code-signing certificate yet, so Windows and your browser
warn about it. This is expected. The steps below may look slightly different on your system.

**When you download it** (Microsoft Edge): the download may be marked "isn't commonly downloaded".
Open the downloads list, click **…** (More actions) next to the file, choose **Keep**, then
**Show more** and **Keep anyway**. Other browsers have a similar "Keep" or "Download anyway" choice.

**When you run it**: Windows SmartScreen shows "Windows protected your PC". Click **More info**, check
that the file name is the TabScoreSync installer, then click **Run anyway**.

**Check the file (optional)**: open the release of your version on the
[releases page on GitHub](https://github.com/shinplaster/TabScoreSync/releases). It lists the SHA-256
checksum of each file (next to the file under **Assets**, and in `SHA256SUMS.txt`). In PowerShell:

```powershell
Get-FileHash .\TabScoreSync-1.0.0-Windows-x64-Setup.exe -Algorithm SHA256
```

The printed hash must be the same as the one on the release page (upper or lower case does not matter). If it is not, do not run the file,
and download it again from the official page.

Only download TabScoreSync from the official pages listed in [Getting help](support.md).

## Update

Close your DAW, then run the installer of the new version. It replaces the old version in place; your
DAW projects and settings are kept.

If the installer reports "TabScoreSync is in use by another application (probably your DAW)", a DAW
that has loaded the plug-in is still running. Close it, then click **Back** and **Next** in the
installer to try again.

## Uninstall

Close your DAW, then open Windows **Settings > Apps > Installed apps** (or **Control Panel > Programs
and Features**) and uninstall **TabScoreSync**.

DAW projects that used TabScoreSync keep their settings and any embedded score. If you install
TabScoreSync again later, these projects open with the plug-in as before.
