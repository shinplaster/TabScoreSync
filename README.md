# TabScoreSync

TabScoreSync is a score viewer for Guitar Pro 7/8 (`.gp`) files that runs as a VST3 plugin (and as a
standalone app) and follows the transport of your DAW. The goal is to show the current bar and beat of
a tablature while you play or record, without leaving the DAW.

The plugin makes no sound: audio is passed through untouched.

## Status

Early development (Phase 0). Only the project scaffold and CI exist so far: an empty plugin that loads
in a host and shows its name, version, plugin format and host. There is no score loading, no rendering
and no transport following yet.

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

A `macos` preset exists (Ninja Multi-Config) and is built by CI, but macOS is not yet a supported or
tested target.

```sh
cmake --preset macos
cmake --build --preset macos-release
ctest --preset macos-release
```

## License

TabScoreSync is licensed under the GNU Affero General Public License, version 3 or (at your option)
any later version (AGPL-3.0-or-later). See [LICENSE](LICENSE).

Contributions are accepted under the same license: by submitting a contribution you agree that it is
licensed under AGPL-3.0-or-later.

TabScoreSync is built with [JUCE](https://juce.com/), used under its AGPLv3 license option.

## Trademarks

Guitar Pro is a trademark of Arobas Music. This project is not affiliated with or endorsed by Arobas Music.

VST is a trademark of Steinberg Media Technologies GmbH.
