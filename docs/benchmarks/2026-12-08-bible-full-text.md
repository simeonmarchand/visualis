# Full-text find in the bundled Bibles

Date: 2026-12-08. Issue #238. `BiblesTest::timesFindingInTheBundledBibles` in `tests/tst_bibles.cpp` took these measurements. It runs only when `VISUALIS_BIBLES_DB` names a built `bibles.sqlite`. The test runs each query 8 times and drops the first as a warm-up. The table gives the median of the other 7. Each search is in KJV and returns at most 50 results, the same as global search asks for.

## Setup

- The machine was a MacBook with an Apple M1, running macOS 15.7.9, with a debug build. Almost all the time is spent in SQLite, which is the system's release library in either build.
- `tools/bible-build` built `bibles.sqlite` from the four USFX files. eBible.org had regenerated BSB, WEB and LSV since their pins, so this run used the current downloads instead of the pinned ones (#240). The text sizes differ by a few percent at most, so the numbers stand.
- The load average was about 2 to 6.

## Size

| | Bytes |
|---|---|
| `bibles.sqlite` without the index | 36,950,016 |
| with the index | 66,895,872 |

The index adds 29.9 MB, and about half of that is a second copy of the verse text. A contentless FTS5 table would add 13 MB, measured the same way. Its rows can't be deleted without SQLite 3.43's `contentless_delete`, though, and the code would have to find each result by decoding the rowid. The bundle already carries Qt and the backgrounds, so the simple table stays for now.

## Results

| Query | Matches in KJV | Median | Best |
|---|---|---|---|
| `the` | 27,435 | 47.6 ms | 47.4 ms |
| `l` (a word being typed) | 14,558 | 22.3 ms | 22.3 ms |
| `and the lord said unto moses` | 117 | 2.9 ms | 2.7 ms |
| `for god so lov` | 2 | 1.2 ms | 1.1 ms |
| `for god so loved` | 1 | 1.0 ms | 1.0 ms |
| `mephibosheth` | 13 | 0.2 ms | 0.2 ms |

### Two common words (#239)

Measured later the same day, on the same machine and debug build. `bibles.sqlite` this time held the KJV download under all four names, because the BSB, WEB and LSV downloads didn't match their pins (#240). Only KJV is searched, so that doesn't change the numbers. `the` took 53.2 ms in this run, against 47.6 ms above, so the two runs differ by about 10 % on their own.

| Query | Matches in KJV | Median | Best |
|---|---|---|---|
| `the` | 27,435 | 53.2 ms | 53.1 ms |
| `and the` | 21,461 | 53.7 ms | 53.5 ms |
| `of the` | 17,405 | 52.3 ms | 52.2 ms |
| `and the ` (the last word finished) | 19,011 | 9.6 ms | 9.6 ms |

Two common words take about as long as one. What makes them slow is the last word matching as a prefix (`the*` takes in `them`, `there` and the rest): once a space finishes the word, the same query takes 9.6 ms. Global search runs the find on the GUI thread after its 120 ms pause, so the operator window can wait up to about 55 ms on a common query. Queries of under three letters aren't searched for verses at all.

Each query makes three passes over its matches in the index. One pass counts them, one finds the phrase matches, and one finds the verses that contain every word. The time grows with how common the query's words are, so a query with a rare word is fast at any length. Global search waits 120 ms after typing stops, and even the worst case fits inside that pause. The search still runs on the GUI thread. If typing lags, #239 can skip queries too short to mean anything or move the find off the GUI thread.

## What this decided

The first version filtered by translation with an unindexed `translation_id` column and ranked results with bm25. With that version, `the` took 315 ms.

- A filter on an unindexed column makes FTS5 read the stored row of every match. Counting `the` in KJV took 186 ms with that filter and 15 ms with a rowid range. Each translation's rows now have their own block of rowids (`translationRows` in `core/scripture/bundledsource.cpp`).
- bm25 scores every match before the limit applies, which cost 86 ms for `the`. Results now list phrase matches first, then verses with the same words anywhere, each group in Bible order. That order needs no score. When the operator half remembers a verse, Bible order is also easier to scan than relevance.
- The count stays a separate query. Folding it into the results query as `count(*) OVER ()` took `the` from 47 to 84 ms and `l` from 22 to 50 ms. The window function reads the stored row of every match before the limit applies.
- A one-word query makes the phrase pass repeat the every-word pass, so `the` and `l` pay for it twice. Skipping it for one word would save some of the 47 ms. That's left out until #239 shows typing needs it.
