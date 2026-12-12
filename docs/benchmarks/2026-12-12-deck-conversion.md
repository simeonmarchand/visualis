# Deck conversion: a 40-slide deck (#343)

Date: 2026-12-12. Code at the commit that adds this file.

Plan 4, Phase 5 says a 40-slide deck should import in under 60 seconds on the church machine. This run is on the development Mac, not the church machine.

## Setup

- MacBook (Apple M1, 16 GB), macOS 15.7.9
- LibreOffice 26.8.3.1 from `/Applications`
- Qt 6.12.0 (Homebrew), Debug build (`debug-tests` preset)
- Heavily loaded: other agents' builds and test runs gave a load average of 44 to 54.
- `VISUALIS_DECK_SLIDES=40 tests/tst_deckimport aRealLibreOfficeConvertsASyntheticDeck`. The test writes a 40-slide OpenDocument deck, one text box per slide, and LibreOffice turns it into a `.pptx`, so the timed import reads a `.pptx`. Real sermon decks with pictures and custom fonts will be slower to convert. The church Mac should get a run with one when there is one.
- The timed part is `convertDeck`. It copies the deck, converts it to PDF with LibreOffice (new temporary profile, macOS fonts config), then draws each page at 1920x1080 and stores it as a PNG in the media folder.

## Results

| Run | To PDF | Drawn and stored (40 slides) | Total |
|---|---|---|---|
| 1 (empty fontconfig cache) | 6.2 s | 1.9 s | 8.1 s |
| 2 | 3.6 s | 1.9 s | 5.5 s |
| 3 | 3.5 s | 1.8 s | 5.3 s |

Each run starts from a new temporary LibreOffice profile, and that costs about 0.6 s: a 40-slide conversion took 3.3 s with a new profile and 2.7 s with a reused one, timed with `soffice` alone.

## Findings

- 40 slides take 5 to 8 s, well under the 60 s target, even on a loaded machine.
- **The first conversion after LibreOffice is installed or updated can take far longer.** The first `soffice` run of the day took 108 s at 2% CPU, then 3.4 s for the same file. macOS was most likely checking the newly updated app. The conversion timeout (`kDeckConversionTimeoutMs`) is 300 s so that this run isn't killed. Installing or updating LibreOffice should be followed by one test import before a service.
- The fontconfig cache is built on the first conversion (about 2.5 s here) and reused after that. The app keeps it in its cache folder.
- The fonts config still matters with LibreOffice 26.8. Without it, a slide in Gill Sans came out in Linux Libertine. With it, Gill Sans was used (spike P4, Finding 1).
