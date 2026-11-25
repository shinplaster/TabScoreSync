# Contributing to TabScoreSync

Thank you for your interest in TabScoreSync.

## Questions and bug reports

Use [GitHub Issues](https://github.com/shinplaster/TabScoreSync/issues); it is the only support
channel. For a bug, please:

- open the Info panel, press **Copy diagnostics** and paste the result (host, versions, build)
- describe what you expected and what happened, with the steps to reproduce it
- if a score is involved, attach a small `.gp` file that shows the problem. Do not attach copyrighted
  scores that you are not allowed to share

Security problems: see [SECURITY.md](SECURITY.md) and report them privately.

## Pull requests

TabScoreSync is maintained by one person, so please open an issue to discuss a larger change before
you start on it. Small fixes are welcome directly.

- Build and test as described in the [README](README.md): the unit tests (`ctest`) must pass, and a
  change to the core library (`src/core/`) should come with tests in `tests/unit/`
- C++20, formatted with the repository's `.clang-format`; comments in English
- Code in `src/core/` must not depend on JUCE GUI or audio modules, and the audio thread
  (`processBlock`) must not allocate, lock or do I/O
- Test scores in `tests/fixtures/` must be your own work (no copyrighted songs)
- New dependencies must have a licence that is compatible with the AGPLv3 (for example MIT, BSD,
  BSL-1.0, Apache-2.0, or OFL for fonts)
- Commit messages in English, in the imperative mood (for example "Add tuplet parsing")

## Licence of contributions

TabScoreSync is licensed under the GNU Affero General Public License, version 3 or (at your option)
any later version. By submitting a contribution you agree that it is licensed under the same terms
(AGPL-3.0-or-later). There is no contributor licence agreement.

The name TabScoreSync and its logo and icon are not licensed for modified versions (see "Trademarks"
in the README).
