# Deck import: the font scan's cost (#484)

Date: 2026-12-12. The code is at the commit that adds this file.

Before LibreOffice converts a deck, the import reads every font file in the folders LibreOffice loads fonts from. It uses the result to list the fonts the deck uses that aren't installed. This note measures how much time that scan adds to an import.

## Setup

- MacBook (Apple M1, 16 GB), macOS 15.7.9
- LibreOffice 26.8.3.1 from `/Applications`
- Qt 6.12.0 (Homebrew), Debug build (`debug-tests` preset)
- Load average 3 to 8 from other agents' builds and test runs.
- `VISUALIS_DECK_SLIDES=40 tests/tst_deckimport aRealLibreOfficeConvertsASyntheticDeck`, the same 40-slide deck as `2026-12-12-deck-conversion.md`. The steps are timed in the order `DeckImport` runs them: `installedFontFaces`, then `convertDeck`. The "To PDF" time includes reading the deck's fonts from the `.pptx`.
- Since #496 the test imports through `DeckImport`, which keeps fontconfig's cache in `~/.qttest/Library/Caches/VisualisTests/tst_deckimport/fontconfig` between runs. Every build and worktree shares it. To measure with an empty cache, delete that folder first.

## Results

| Run | Font scan (2487 faces) | To PDF | Drawn and stored | Total |
|---|---|---|---|---|
| 1 | 1.6 s | 3.5 s | 2.0 s | 7.1 s |
| 2 | 1.5 s | 3.4 s | 2.0 s | 7.0 s |
| 3 | 1.5 s | 3.4 s | 2.0 s | 6.9 s |

## Findings

- The font scan adds about 1.5 s to each PowerPoint import, which is about a fifth of the total. It runs on the import's thread and stops when the import is cancelled.
- The font scan costs the same on every PowerPoint import, because the import keeps no font list between runs. Keynote and OpenDocument imports skip it. If imports ever need to be faster, caching the list until the font folders change would remove most of that 1.5 s.
- An old `.ppt` needs a second LibreOffice run, which converts it to the `.pptx` that the import reads fonts from. A 3-slide synthetic `.ppt` took 4.6 s in total, against about 3.5 s for the same deck as `.pptx`.
