# Security policy

## Supported versions

Security fixes are made for the latest release of TabScoreSync. Please update to the latest version
before you report a problem.

## Reporting a vulnerability

Please do **not** open a public issue for a security problem.

Report it privately through GitHub instead: open the
[Security tab](https://github.com/shinplaster/TabScoreSync/security) of this repository and choose
**Report a vulnerability** (GitHub's private vulnerability reporting). Only the maintainer can see the
report.

Useful details:

- the version and build (Info panel > **Copy diagnostics**, or the About box)
- the host (DAW) and the operating system
- the steps or the file that trigger the problem. A `.gp` file or a saved plug-in state that crashes or
  hangs TabScoreSync is the most helpful thing you can send; please attach it to the private report only

TabScoreSync is maintained by one person in their spare time, so please allow some days for a first
answer. You will be told when a fix is released, and you will be credited in the release notes if you
wish.

## Scope

TabScoreSync reads `.gp` files and the plug-in state stored in DAW projects, which may come from
untrusted sources. Crashes, hangs, excessive memory use or file access caused by such input are in
scope. The parsers are fuzzed (see `tests/fuzz/`).
