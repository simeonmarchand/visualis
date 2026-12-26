# Deck conversion: a 40-slide deck (#343)

Date: 2026-12-12. The code is at the commit that adds this file.

Plan 4, Phase 5 says a 40-slide deck should import in under 60 seconds on the church machine. This run is on the development Mac, not the church machine.

## Setup

- MacBook (Apple M1, 16 GB), macOS 15.7.9
- LibreOffice 26.8.3.1 from `/Applications`
- Qt 6.12.0 (Homebrew), Debug build (`debug-tests` preset)
- Other agents' builds and test runs kept the load average between 44 and 54.
- `VISUALIS_DECK_SLIDES=40 tests/tst_deckimport aRealLibreOfficeConvertsASyntheticDeck`. The test writes a 40-slide OpenDocument deck with one text box per slide. LibreOffice turns it into a `.pptx`, so the timed import reads a `.pptx`. Real sermon decks with pictures and custom fonts may be slower to convert. When a real deck is available, run the test with it on the church Mac.
- Since #496 the test imports through `DeckImport`, which keeps fontconfig's cache in `~/.qttest/Library/Caches/VisualisTests/tst_deckimport/fontconfig` between runs. Every build and worktree shares it. To measure with an empty cache, as in run 1, delete that folder first.
- The timed part is `convertDeck`. It copies the deck and converts it to PDF with LibreOffice, using a new temporary profile and the macOS fonts config. It then draws each page at 1920x1080 and stores it as a PNG in the media folder.

## Results

| Run | To PDF | Drawn and stored (40 slides) | Total |
|---|---|---|---|
| 1 (empty fontconfig cache) | 6.2 s | 1.9 s | 8.1 s |
| 2 | 3.6 s | 1.9 s | 5.5 s |
| 3 | 3.5 s | 1.8 s | 5.3 s |

Each run starts from a new temporary LibreOffice profile, which costs about 0.6 s. Timed with `soffice` alone, a 40-slide conversion took 3.3 s with a new profile and 2.7 s with a reused one.

## Straight to PNG (#618)

Date: 2026-12-26. LibreOffice now draws each slide to a PNG itself instead of making a PDF. Same Mac, deck and LibreOffice version, at a load average of about 4. One run, with fontconfig's cache already built.

| Font scan | LibreOffice draws 40 slides | Stored | Total |
|---|---|---|---|
| 1.5 s | 5.1 s | 2.2 s | 8.7 s |

The runs above leave out the font scan, which came later (#484). LibreOffice takes about 1.5 s longer than it took to make the PDF.

## Findings

- 40 slides take 5 to 8 s on a machine with a load average of 44 to 54. The target is 60 s.
- **A cold first conversion can take over 100 s.** The first `soffice` run of the session took 108 s at 2% CPU. The same file then converted in 3.4 s. The cause wasn't found. LibreOffice had been installed a month earlier (2026-11-10), so it wasn't a check of a newly installed app. The conversion timeout (`kDeckConversionTimeoutMs`) is 300 s so that a run like this isn't killed. Before a service, run one test import so that LibreOffice has started once.
- The first conversion builds the fontconfig cache, which took about 2.5 s here. Later conversions reuse it. The app keeps the cache in its cache folder.
- The fonts config still matters with LibreOffice 26.8. Without it, a slide in Gill Sans came out in Linux Libertine. With it, the slide used Gill Sans (spike P4, Finding 1).
