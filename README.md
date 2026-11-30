<img src="resources/vst/VST_Compatible_Logo_Steinberg.svg" alt="VST Compatible" width="80" height="51" align="right">

# TabScoreSync

TabScoreSync is a score viewer for Guitar Pro 7/8 (`.gp`) files that runs as a VST® 3 plug-in (and as a
standalone app) and follows the transport of your DAW. The goal is to show the current bar and beat of
a tablature while you play or record, without leaving the DAW.

The plugin makes no sound: audio is passed through untouched.

## Status

Version 1.0.0 is the first release, for Windows (VST3 plug-in and standalone app); it has not been
published yet. The code also builds as a VST3 plug-in, a standalone app and an Audio Unit on macOS
(Universal: Apple silicon and Intel); macOS releases will follow once the installer is signed and
notarized. TabScoreSync opens `.gp` files and shows them as tablature, standard notation or both, with
playing techniques, and a cursor that follows the bar and beat of the host's transport (including
repeats and tempo changes), on light or dark paper. The score can be saved inside the plug-in state, so
a project opens without the original file. The standalone app has a built-in transport for practising:
repeat of the whole song or a range of bars, count-in, a speed trainer, a metronome click, playback of
the audio track embedded in a `.gp` file (WAV or MP3, time-stretched with the pitch kept), and keys to
move through the score bar by bar and section by section.

The installers are not code-signed or notarized yet, so Windows SmartScreen and macOS Gatekeeper warn
about them.

## Building (Windows)

Requirements:

- Windows 10 or later, x64
- Visual Studio 2022 or the Visual Studio Build Tools 2022 (C++ workload, Windows SDK)
- CMake 3.25 or later (the copy bundled with Visual Studio works)
- Git (JUCE and Catch2 are downloaded automatically at configure time)

```powershell
cmake --preset windows
cmake --build --preset windows-release
ctest --preset windows-release
```

Outputs (Release):

- VST3: `build/windows/src/plugin/TabScoreSync_artefacts/Release/VST3/TabScoreSync.vst3`
- Standalone: `build/windows/src/plugin/TabScoreSync_artefacts/Release/Standalone/TabScoreSync.exe`

Useful CMake options:

| Option | Default | Description |
| --- | --- | --- |
| `TSS_BUILD_TESTS` | `ON` | Build the unit tests (fetches Catch2). |
| `TSS_VST3_COPY_DIR` | empty | If set, copy the built VST3 bundle into this directory after each build, e.g. in PowerShell `-DTSS_VST3_COPY_DIR="$env:LOCALAPPDATA/Programs/Common/VST3"` (in cmd.exe: `%LOCALAPPDATA%`). |

## Building (macOS)

The `macos` preset (Ninja Multi-Config) builds a Universal binary (arm64 and x86_64) of the VST3 plug-in,
the Audio Unit and the standalone app; it is built and tested by CI on request.

```sh
cmake --preset macos
cmake --build --preset macos-release
ctest --preset macos-release
```

## Installers

Unsigned installers can be built from the artefacts of a Release build. The version is taken from
`project(TabScoreSync VERSION ...)` in the top-level `CMakeLists.txt`, and the installers are written to
`build/installer/`. They install for all users (administrator rights are required); VST3, Audio Unit
(macOS) and Standalone can be selected individually.

Windows (needs [Inno Setup 6](https://jrsoftware.org/isinfo.php), e.g. `winget install JRSoftware.InnoSetup`):

```powershell
./packaging/windows/build-installer.ps1 -Build   # -Build runs cmake --build first
# -> build/installer/TabScoreSync-<version>-Windows-x64-Setup.exe
```

macOS (needs the Xcode Command Line Tools):

```sh
cmake --build --preset macos-release
packaging/macos/build-pkg.sh
# -> build/installer/TabScoreSync-<version>-macOS.pkg
```

The macOS package has no uninstaller; the installed `README.txt` lists the files to remove. CI builds
both installers and keeps them as workflow artifacts. Code signing and notarization are not set up yet.

## Support

Questions, bug reports and feature requests go to
[GitHub Issues](https://github.com/shinplaster/TabScoreSync/issues). When something does not follow your
DAW as expected, open the Info panel, press **Copy diagnostics** and paste the result into the issue.
Please do not attach copyrighted scores; a small `.gp` file that shows the problem is best.

Security problems: please report them privately as described in [SECURITY.md](SECURITY.md).

## License

TabScoreSync is licensed under the GNU Affero General Public License, version 3 or (at your option)
any later version (AGPL-3.0-or-later). See [LICENSE](LICENSE).

Contributions are accepted under the same license: by submitting a contribution you agree that it is
licensed under AGPL-3.0-or-later. See [CONTRIBUTING.md](CONTRIBUTING.md).

TabScoreSync is built with [JUCE](https://juce.com/), used under its AGPLv3 license option. The standalone
app also uses Signalsmith Stretch and Signalsmith Linear (MIT) to change the speed of the audio track. The Windows
standalone app also uses the headers of Steinberg's ASIO® SDK that JUCE bundles, under the SDK's GPLv3 option
(GPLv3 and AGPLv3 section 13 allow the combination). The full list is in
[packaging/THIRD_PARTY_NOTICES.txt](packaging/THIRD_PARTY_NOTICES.txt).

## Trademarks

The name TabScoreSync and the TabScoreSync logo and app icon (`resources/icon/` and `site/assets/brand/`,
including any lettering) identify this product. As an additional term under section 7(e) of the AGPLv3, no
rights under trademark law are granted for them. The logo and icon files themselves are under
AGPL-3.0-or-later like the rest of the code, but a modified version of TabScoreSync, or one that you
distribute as your own product, must use a different name and must replace the logo and icon.

Guitar Pro is a trademark of Arobas Music. This project is not affiliated with or endorsed by Arobas Music.

VST® is a registered trademark of Steinberg Media Technologies GmbH. ASIO is a registered trademark of
Steinberg Media Technologies GmbH.
