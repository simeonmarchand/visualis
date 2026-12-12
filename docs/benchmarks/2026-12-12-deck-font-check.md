# Deck import: the font check's cost (#484)

Date: 2026-12-12. The code is at the commit that adds this file.

Before LibreOffice converts a deck, the import reads every font file in the folders LibreOffice draws from, so it can list the fonts the deck uses that aren't installed. This measures what that adds to an import.

## Setup

- MacBook (Apple M1, 16 GB), macOS 15.7.9
- LibreOffice 26.8.3.1 from `/Applications`
- Qt 6.12.0 (Homebrew), Debug build (`debug-tests` preset)
- Load average 3 to 8 from other agents' builds and test runs.
- `VISUALIS_DECK_SLIDES=40 tests/tst_deckimport aRealLibreOfficeConvertsASyntheticDeck`, the same 40-slide deck as `2026-12-12-deck-conversion.md`. Timed as `DeckImport` runs it: `installedFontFaces`, then `convertDeck`. "To PDF" includes reading the deck's fonts from the `.pptx`.

## Results

| Run | Font scan (2487 faces) | To PDF | Drawn and stored | Total |
|---|---|---|---|---|
| 1 | 1.6 s | 3.5 s | 2.0 s | 7.1 s |
| 2 | 1.5 s | 3.4 s | 2.0 s | 7.0 s |
| 3 | 1.5 s | 3.4 s | 2.0 s | 6.9 s |

## Findings

- The scan adds about 1.5 s to each import, about a fifth of the total. It runs on the import's thread and stops when the import is cancelled.
- It's the same on every import, because nothing is kept between imports. Keeping the list until the font folders change would remove most of it, if imports ever need to be faster.
- An old `.ppt` adds a second LibreOffice run to make the `.pptx` the fonts are read from. A 3-slide synthetic `.ppt` took 4.6 s in all, against about 3.5 s for the same deck as `.pptx`.
