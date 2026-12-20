# Passage paste: timing checks against a baseline (#298)

Date: 2026-12-10. Three checks in `tests/tst_passagepaste.cpp` had fixed wall-clock bounds: `aLongLineIsQuick`, `aLongNumberedListPastTheCountIsQuick`, and `manyRepeatedNumbersAreQuick`. Under AddressSanitizer on a loaded Mac, two of them failed without any regression. A loaded machine slows a CPU-bound parse as much as any other program. Each check now also times its first tenth parsed ten times, in the same run, as a baseline. It asserts that the full paste takes less than three times as long as that baseline. A linear parse takes about as long as the baseline. A quadratic parse takes about ten times as long.

## Setup

The function `timeParsing` in the test file does the timing. Each round parses the tenth ten times and then the full paste once, and divides the second time by the first. The check uses the median of the rounds' ratios, or the mean of the middle two when the count is even. Because each ratio compares samples from the same round, a change in load between rounds cancels out. The median also leaves out a round where one sample ran on a slower core. `timeParsing` runs at least three rounds, and keeps going until the full paste has run for 300 ms in total. Since #334 the times are the thread's CPU time, not wall time, as the last section explains. Times are in nanoseconds, because `aLongLineIsQuick` parses in 3 to 4 ms in a debug build. When a check fails, its message gives the median, the lowest and highest round, and the median full-paste time. It also lists every round's times when there are five rounds or fewer.

An earlier version kept the best time of each sample across rounds and divided those. That throws away which samples ran together: the best baseline can come from a quiet moment and every full paste from a loaded one. It also read high. The prefix-copying regression below measured 4.6 that way, and 2.9 as a median of per-round ratios, where every round read 2.6 to 3.1.

## Results

The tests measured these medians on the development machine:

| Build, load average | `aLongLineIsQuick` | `aLongNumberedListPastTheCountIsQuick` | `manyRepeatedNumbersAreQuick` |
|---|---|---|---|
| Debug, about 10 | 0.91 to 0.94 | 0.85 to 0.96 | 0.92 to 1.03 |
| Asan, about 10 | 0.81 to 0.89 | 0.99 to 1.00 | 0.96 to 1.01 |
| Asan, 10 to 12, beside a debug `ctest -j8` | 0.75 to 0.88 | 0.98 to 0.99 | 0.97 to 1.01 |
| Asan, 60 to 100, beside a debug and an asan `ctest -j8` | 0.85 to 1.00 | 1.02 to 1.04 | 1.01 to 1.23 |

`aLongLineIsQuick` ran 6 to 48 rounds; the other two ran 3.

## Why ten tenths, not one

An earlier version timed the tenth once, so a linear parse should have given a ratio of 10. The measured ratio ranged from 9.6 to 15. A sample a tenth as long can run entirely between other programs' time slices on the CPU. The full paste cannot, so the ratio changed with load. Parsing the tenth ten times makes the two samples about the same length.

## Run time

Each round parses the paste twice over, once whole and once as ten tenths, so the checks take about twice as long as timing the full paste alone. Under asan, the three checks took 17 to 30 s together at load averages of 10 to 12, and 125 to 131 s at 60 to 100. A quadratic regression under asan and heavy load could run past QtTest's per-function timeout (5 minutes by default). The test still fails, with a timeout instead of the ratio message.

## Checked by breaking the parser on purpose

Each row below is one regression put back into the parser in a debug build. The parser was restored after each run.

| Regression put back | Check | Median ratio | Result |
|---|---|---|---|
| #232's per-candidate look-ahead in `placeMarkers` | `manyRepeatedNumbersAreQuick` | 7.33 | Fails |
| A loop over every later candidate for each candidate, in `placeMarkers` | `aLongNumberedListPastTheCountIsQuick` | 3.96 | Fails |
| A loop over every later candidate for each candidate, in `placeMarkers` | `manyRepeatedNumbersAreQuick` | 7.57 | Fails |
| Copying and trimming every 5th prefix of each line, in `scriptureLines` | `aLongLineIsQuick` | 4.00 to 4.07 | Fails |
| Copying and trimming every 10th prefix of each line, in `scriptureLines` | `aLongLineIsQuick` | 2.86 to 2.94 | Passes |

`aLongNumberedListPastTheCountIsQuick` passes with the look-ahead put back, as its comment says. Verse numbers stop at 999, so this check bounds the parse time and does not catch that rescan.

The ratio catches a quadratic step only once that step takes about three times as long as the linear work: with full = L + Q and the baseline = L + Q/10, the ratio passes 3 once Q is about 2.9 L. Copying every 10th prefix sits right at that line, and every 5th prefix is over it. A smaller quadratic step stays small in use: `parsePastedPassage` reads only the first 100,000 characters (`kMaxPasteLength`), and the test's paste is about 99,000, so the test already measures the longest paste anyone can make. A step that passes here at 2.9 costs at most about 2.9 times the linear work, or roughly 4 ms becoming 12 ms in debug. Real quadratic regressions read 7 to 10, and the old fixed 500 ms bound only caught a step about 120 times the linear work. A bound of 2 would leave too little room: correct code has read up to 1.23.

#298 failed under AddressSanitizer while a debug `ctest -j8` ran on the same machine. Under those conditions, and with an asan `ctest -j8` added, all three checks passed.

## Thread CPU time, not wall time (#334)

Date: 2026-12-20. On loaded Macs, `aLongLineIsQuick` kept failing with medians of 3.5 to 17, and the other two checks never failed. The cause was where the full paste fell within the thread's time slices. The samples in `aLongLineIsQuick` last about 4 ms, less than one slice of the macOS scheduler. When the ten tenths fit in what was left of a slice, the full paste ran past the end of that slice. It then waited behind every other runnable program, and this happened in round after round. In one loaded round, the full paste took 58.1 ms of wall time and the tenths took 6.0 ms. Their CPU times were 6.4 ms and 6.0 ms. The other two checks parse for 250 to 380 ms per sample, across many slices, so both samples take an even share of the waits.

The samples now use the thread's CPU time, read from `CLOCK_THREAD_CPUTIME_ID`. That clock doesn't count time spent waiting for a CPU. The bound stays at 3 and the check still takes the median of rounds. A round can still read high when one sample runs on an efficiency core, but the median leaves that round out. Windows only compiles the tests, so it keeps wall time.

These runs used an 8-core Mac with 4 performance and 4 efficiency cores, in a debug build, with busy loops added to the other worktrees' load. A "CPU, same rounds" row comes from the same runs as the wall row above it, with each sample timed on both clocks.

| Load | Measure | Runs | Failures | Medians of `aLongLineIsQuick` |
|---|---|---|---|---|
| About 5, no busy loops | Wall and CPU, both | 3 | 0 | 0.94 both |
| About 40, 24 busy loops | Wall | 15 | 0 | 0.56 to 1.67 |
| About 40, 24 busy loops | CPU, same rounds | 15 | 0 | 0.85 to 1.00 |
| About 79, 64 busy loops | Wall | 15 | 5 | 0.27 to 17.35 |
| About 79, 64 busy loops | CPU, same rounds | 15 | 0 | 0.71 to 1.25 |
| 74 to 190, 64 busy loops | CPU | 20 | 0 | 0.86 to 1.00 |

In the two loaded "CPU, same rounds" rows, no single round's CPU ratio passed 3. The highest of 376 rounds was 2.22. Those probe runs stopped after 300 ms of wall time, so they had 4 to 24 rounds each. The shipped check stops after 300 ms of CPU time. It ran 70 to 77 rounds unloaded and 42 to 44 in the last row, so its median is steadier than these rows show.

With the "every 5th prefix" regression from the table above put back, the CPU-time check reads 3.98 at a load of about 5 and fails. Wall time read 4.00 to 4.07 for the same regression. Under 64 busy loops, at a load of about 74, the check failed all 5 runs, with medians of 3.36 to 4.36. Without load, CPU time and wall time give the same numbers, so the check catches the same regressions as before.
