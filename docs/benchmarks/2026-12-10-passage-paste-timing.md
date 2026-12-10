# Passage paste: timing checks against a baseline (#298)

Date: 2026-12-10. Three checks in `tests/tst_passagepaste.cpp` (`aLongLineIsQuick`, `aLongNumberedListPastTheCountIsQuick`, `manyRepeatedNumbersAreQuick`) had fixed wall-clock bounds. Under asan on a loaded Mac they failed with no regression, because load stretches a CPU-bound parse like anything else. Each check now times the full paste against its first tenth parsed ten times, in the same run, and asserts that the full paste takes under three times as long. A linear parse takes about as long as the baseline; a quadratic one takes about ten times as long.

## Setup

`timeParsing` in the test file. It takes the best of each sample, in turns, for at least three rounds and until the full paste has had 300 ms in all. Times are in nanoseconds: `aLongLineIsQuick` parses in 3 to 4 ms in debug.

## Results

Measured by the tests on the development machine, debug build:

| Check | Full paste / ten tenths |
|---|---|
| `aLongLineIsQuick` | 0.87 to 0.94 |
| `aLongNumberedListPastTheCountIsQuick` | 0.96 |
| `manyRepeatedNumbersAreQuick` | 1.00 |

Across builds and load the ratios stayed between 0.8 and 1.2.

## Why ten tenths, not one

An earlier version timed the tenth once, so a linear parse should have read 10. It read 9.6 to 15. A sample a tenth as long can slip between other programs' turns on the CPU, and the full paste can't, so the ratio swung with load. Parsing the tenth ten times makes both samples about as long.

## Checked by breaking the parser on purpose

In debug, putting each regression back and restoring the parser after:

| Regression put back | Check | Full paste / ten tenths (full paste) |
|---|---|---|
| #232's per-candidate look-ahead in `placeMarkers` | `manyRepeatedNumbersAreQuick` | 6.9 (18,994 ms), fails |
| A loop over every later candidate for each one, in `placeMarkers` | `aLongNumberedListPastTheCountIsQuick` | 3.9 (2,829 ms), fails |
| The same | `manyRepeatedNumbersAreQuick` | 9.5 (22,808 ms), fails |
| Copying and trimming every 10th prefix of each line, in `scriptureLines` | `aLongLineIsQuick` | 4.6 (41 ms), fails |

`aLongNumberedListPastTheCountIsQuick` passes with the look-ahead put back, as its comment says: verse numbers stop at 999, so it bounds the parse rather than catching that rescan.

The ratio catches a quadratic step only once it outweighs the linear work. Copying every 100th prefix instead of every 10th added 3 ms to a 4 ms parse, and `aLongLineIsQuick` passed at 1.2.

Under asan beside a debug `ctest -j8`, which is how #298 failed, all three checks passed.
