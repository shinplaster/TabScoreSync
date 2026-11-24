Inputs that the fuzzers (tests/fuzz) found, replayed by tests/unit/FuzzRegressionTests.cpp.

  gp_archive/    a .gp file            -> fuzz_gp_archive
  gpif_xml/      the text of a score.gpif -> fuzz_gpif_xml
  plugin_state/  saved plugin state bytes -> fuzz_plugin_state

Rules:
  - MINIMISED inputs only (libFuzzer: -minimize_crash=1). Keep each file small (a few KB at most).
  - Only inputs made by mutating our own fixtures (tests/fixtures/*.gp) or by hand. Never add a third-party score.
  - Add a file only after the bug it shows is fixed; the test then keeps it fixed. Name it after the bug
    (for example bar_count_overflow.gp), not after the libFuzzer artifact hash.
  - Other files in these folders (README.txt excepted) are all replayed: delete a file that is not needed.
