# Global search over a 2000-song library

Date: 2026-11-30. Issue #160. Measured by `SearchTest::searchingTwoThousandSongs` in `tests/tst_search.cpp`, which asserts only that a search over the built cache takes under 1 s and that the event loop gets a turn between batches while the cache is built (a 1 ms timer ticks at least 10 times). Wall-clock bounds on the build flaked under asan and parallel test runs. These are the numbers it logged on the development machine. After the PR #168 review the reads go through `Library::writeNow`, which adds two `PRAGMA busy_timeout` statements per 25-song batch. Re-measured afterwards, the first search took 240 to 257 ms in release and 414 to 430 ms in debug, and searches over the built cache were unchanged: within this machine's noise.

## Setup

- MacBook (Apple M1), macOS 15.7.9, `QT_QPA_PLATFORM=offscreen`
- 2001 synthetic songs, each with six groups of three four-line slides, seven words a line, drawn from a 32-word vocabulary that includes accented words. That's about 5.4 million characters of lyrics.
- Other agents' builds were running at the same time (load average about 16).
- "Held" is the longest gap between ticks of a 1 ms precise timer while the test runs. With nothing running, the idle gap was already 21 ms at this load, so values up to about 25 ms are this machine's floor, not the search.

## Results

| Measurement | Release | Debug |
|---|---|---|
| First search, which builds the cache | 220 to 244 ms | 339 to 411 ms |
| Search after a song changed (cache rebuilt) | 220 to 226 ms | 344 to 411 ms |
| Rare lyric phrase, cache built | 5 to 6 ms | 6 to 7 ms |
| Common word matching all 2000 songs, cache built | 2 to 3 ms | 7 to 8 ms |
| Longest the GUI thread was held | 14 to 27 ms (idle floor 21 ms) | 23 to 37 ms |
| Longest single cache-building step | 5 ms | 5 ms |

## What this decided

The first version built the cache in one go, on the GUI thread, the first time a search ran after the songs changed. That held the GUI thread for 207 ms in release and 360 ms in debug. Of the release time, 106 ms went to reading the songs (SQLite and the slides' JSON) and 95 ms to folding the text.

Now the cache is built a batch of 25 songs at a time, for at most 5 ms per event (`GlobalSearch::kBuildBudgetMs`, the same budget an import's saves get, #77). Results show up about a quarter of a second after the first search, or after the songs change. Until then the previous results stay. Once the cache is built, a search takes a few milliseconds, well under the 120 ms typing pause.

Typing in the sidebar's song filter emits `songsChanged` but changes no song, so it doesn't rebuild the cache.

## Fuzzy matching (#183)

Date: 2026-12-01. The same test now also times three fuzzy queries over the built cache: letters scattered through titles ("hlylmb", 7 songs match), a typo ("neddle"), and a long query ("worthy is the lamb who was slain"). Each title is scored per query word: as typed, with one typo, or by its letters in order (`fuzzyScore` in `core/library/searchtext.cpp`). Lyrics still match as a phrase within one slide. The test still asserts only that every search over the built cache takes under 1 s.

These queries time the scoring paths; they don't check ranking. The synthetic vocabulary has no near misses, so "neddle" has only "Needle" to find. Ranking between close titles is tested in `fuzzyScoreRanksTheCloserTitleHigher`, `fuzzyAndMistypedQueriesFindTheSongMeantFirst` and `aTypoOfAWordComesBeforeLettersInOrder`.

Main (`75eb3cf`) and this branch were built in release and run alternately, three runs each, at a load average of about 10.

| Measurement (release) | main | fuzzy matching |
|---|---|---|
| First search, which builds the cache | 210 to 213 ms | 215 to 216 ms |
| Search after a song changed (cache rebuilt) | 220 to 222 ms | 222 to 224 ms |
| Rare lyric phrase, cache built | 5 ms | 7 ms |
| Common word matching all 2000 songs | 2 ms | 2 ms |
| Scattered letters | n/a | 7 ms |
| A typo | n/a | 7 to 8 ms |
| A long query (seven words) | n/a | 7 ms |
| Longest the GUI thread was held | 14 to 19 ms | 15 ms |

Scoring titles adds about 2 ms to a search over the built cache, well under the 120 ms typing pause. A query longer than 64 characters skips title scoring (it's longer than any title), so pasting a long line costs only the lyric scan.

## Bound by a baseline from the same run (#298)

Date: 2026-12-10. Under asan on a loaded Mac, the fixed 1 s bound failed. Load slows any CPU-bound work, and the search is CPU-bound. The test now times a baseline in the same run. The baseline folds every slide's lyrics with `searchKey`, which is the work the cache saves on each search. The test runs three rounds; each folds once and then runs each of the five searches over the built cache once. For each search it divides the search's time by the fold's time in the same round, and asserts that the median of the three rounds is under half. Comparing within a round means a change in load between rounds cancels out, and the median drops a round where one sample was preempted.

The test measured these on the development machine. The share is a search's time over the fold's, the median of three rounds, across the five searches:

| Build, load average | Folding the lyrics | Search's share of the fold |
|---|---|---|
| Debug, about 10 | 429 to 531 ms | 0.12 to 0.15 |
| Asan, about 10 | 1287 to 1732 ms | 0.13 to 0.14 |
| Asan, 10 to 12, beside a debug `ctest -j8` | 812 to 1916 ms | 0.11 to 0.15 |
| Asan, 60 to 100, beside a debug and an asan `ctest -j8` | 4314 to 11662 ms | 0.09 to 0.15 |

An earlier version kept the best of three of the fold and of each search separately and divided those. That throws away which samples ran together: the best fold can come from a quiet moment and every run of a search from a loaded one. It measured these, best of three:

| Build, load average | Folding the lyrics | Searches over the built cache | Ratio |
|---|---|---|---|
| Debug, about 11 | 453 to 461 ms | 53 to 73 ms | 6 to 9 |
| Asan, about 3 | 782 to 955 ms | 98 to 149 ms | 6 to 8 |
| Asan, 13 to 49, beside `ctest -j8` | 1423 to 4536 ms | 158 to 742 ms | 5 to 9 |

In debug, title scoring with `fuzzyScore` takes most of a search, 40 to 70 ms. The lyric scan takes 1 to 14 ms. The debug build doesn't optimize the core code, but Homebrew's Qt is built optimized. Folding splits its time between core code and Qt in a similar mix, so the ratio holds across builds.

Breaking the search on purpose in debug shows that the bound catches regressions. With each slide folded again in every search, a search took 278 ms against a 249 ms fold in the median round, a share of 1.12. With the song search run four times, a search took 137 ms against 254 ms, a share of 0.54. The bound failed both. With the earlier best-of-three version they measured 274 ms against 245 ms and 134 ms against 244 ms, and also failed. The old 1 s bound passed both. Four times slower is about where the bound sits: at a share of 0.15, a search that got four times slower reads 0.6, but one at 0.09 reads 0.36 and passes.

The test now runs each of the five searches three times. The `longestGapMs` value in the "GUI thread held" log line now covers 15 searches over the built cache instead of 5. It reads higher than before, and the rise is not a regression. The log line's times are now medians of the three rounds.
