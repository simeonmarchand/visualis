# Passage paste: timing checks against a baseline (#298)

Date: 2026-12-10. Three checks in `tests/tst_passagepaste.cpp` had fixed wall-clock bounds: `aLongLineIsQuick`, `aLongNumberedListPastTheCountIsQuick`, and `manyRepeatedNumbersAreQuick`. Under AddressSanitizer on a loaded Mac, they failed without any regression. A loaded machine slows a CPU-bound parse as much as any other program. Each check now also times its first tenth parsed ten times, in the same run, as a baseline. It asserts that the full paste takes less than three times as long as that baseline. A linear parse takes about as long as the baseline. A quadratic parse takes about ten times as long.

## Setup

The function `timeParsing` in the test file does the timing. It alternates between the two samples and keeps the best time of each. It runs at least three rounds, and keeps going until the full paste has run for 300 ms in total. Times are in nanoseconds, because `aLongLineIsQuick` parses in 3 to 4 ms in a debug build.

## Results

The tests measured these ratios on the development machine in a debug build:

| Check | Full paste / ten tenths |
|---|---|
| `aLongLineIsQuick` | 0.87 to 0.94 |
| `aLongNumberedListPastTheCountIsQuick` | 0.96 |
| `manyRepeatedNumbersAreQuick` | 1.00 |

Across builds and load levels, the ratios stayed between 0.8 and 1.2.

## Why ten tenths, not one

An earlier version timed the tenth once, so a linear parse should have given a ratio of 10. The measured ratio ranged from 9.6 to 15. A sample a tenth as long can run entirely between other programs' time slices on the CPU. The full paste cannot, so the ratio changed with load. Parsing the tenth ten times makes the two samples about the same length.

## Checked by breaking the parser on purpose

Each row below is one regression put back into the parser in a debug build. The parser was restored after each run.

| Regression put back | Check | Full paste / ten tenths | Full paste time | Result |
|---|---|---|---|---|
| #232's per-candidate look-ahead in `placeMarkers` | `manyRepeatedNumbersAreQuick` | 6.9 | 18,994 ms | Fails |
| A loop over every later candidate for each candidate, in `placeMarkers` | `aLongNumberedListPastTheCountIsQuick` | 3.9 | 2,829 ms | Fails |
| A loop over every later candidate for each candidate, in `placeMarkers` | `manyRepeatedNumbersAreQuick` | 9.5 | 22,808 ms | Fails |
| Copying and trimming every 10th prefix of each line, in `scriptureLines` | `aLongLineIsQuick` | 4.6 | 41 ms | Fails |

`aLongNumberedListPastTheCountIsQuick` passes with the look-ahead put back, as its comment says. Verse numbers stop at 999, so this check bounds the parse time and does not catch that rescan.

The ratio catches a quadratic step only once that step takes about three times as long as the linear work. Copying every 100th prefix instead of every 10th added 3 ms to a 4 ms parse, and `aLongLineIsQuick` passed with a ratio of 1.2.

#298 failed under AddressSanitizer while a debug `ctest -j8` ran on the same machine. Under those conditions, all three checks passed.
