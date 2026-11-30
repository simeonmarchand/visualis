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
