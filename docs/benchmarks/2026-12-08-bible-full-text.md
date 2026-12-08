# Full-text find in the bundled Bibles

Date: 2026-12-08. Issue #238. Measured by `BiblesTest::timesFindingInTheBundledBibles` in `tests/tst_bibles.cpp`, which runs only when `VISUALIS_BIBLES_DB` names a built `bibles.sqlite`. Each query runs 7 times; the first is dropped as a warm-up, and the table gives the median of the other 6. Searches are in KJV, at most 50 results, as global search asks for them.

## Setup

- MacBook (Apple M1), macOS 15.7.9, debug build. The time is almost all in SQLite, which is the system's release library either way.
- `bibles.sqlite` built by `tools/bible-build` from the four USFX files. eBible.org had regenerated BSB, WEB and LSV since their pins, so this run used the current downloads, not the pinned ones (#240). The text sizes are within a few percent of each other, so the numbers stand.
- Load average about 2 to 6.

## Size

| | Bytes |
|---|---|
| `bibles.sqlite` without the index | 36,950,016 |
| with the index | 66,895,872 |

The index adds 29.9 MB, about half of it a second copy of the verse text. A contentless FTS5 table would add 13 MB (measured the same way), but its rows can't be deleted without SQLite 3.43's `contentless_delete`, and results would have to be found by decoding the rowid. The bundle already carries Qt and the backgrounds, so the simple table won for now.

## Results

| Query | Matches in KJV | Median | Best |
|---|---|---|---|
| `the` | 27,435 | 47.3 ms | 47.1 ms |
| `l` (a word being typed) | 14,558 | 22.3 ms | 22.2 ms |
| `and the lord said unto moses` | 117 | 2.7 ms | 2.7 ms |
| `for god so lov` | 2 | 1.1 ms | 1.1 ms |
| `for god so loved` | 1 | 1.0 ms | 1.0 ms |
| `mephibosheth` | 13 | 0.2 ms | 0.2 ms |

A query costs three passes over its matches in the index (the count, the phrase matches, every-word matches), so the time grows with how common its words are, and a query with a rare word is fast however long it is. Global search waits 120 ms after typing stops, so even the worst case fits inside that pause. It still runs on the GUI thread, though: #239 can skip queries too short to mean anything, or move the find off the thread if typing feels it.

## What this decided

The first version filtered by translation with an unindexed `translation_id` column and ranked results with bm25. `the` took 315 ms:

- A filter on an unindexed column makes FTS5 read every match's stored row: counting `the` in KJV took 186 ms that way and 15 ms as a rowid range. Each translation's rows now have a block of rowids of their own (`translationRows` in `core/scripture/bundledsource.cpp`).
- bm25 scores every match before the limit applies: 86 ms for `the`. Results now come phrase matches first, then the same words anywhere, each in Bible order, which needs no score. For finding a verse the operator half remembers, Genesis-to-Revelation order is also easier to scan than relevance.
- The count stays a query of its own. Folding it into the results query as `count(*) OVER ()` took `the` from 47 to 84 ms and `l` from 22 to 50 ms: the window reads every match's stored row before the limit applies.
