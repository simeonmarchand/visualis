# Embedded fonts in .pptx (#516)

PowerPoint can save a deck's fonts inside the .pptx ("Embed fonts in the file"). The question was whether the LibreOffice the app finds (#342) draws the slides with those fonts, so a deck renders right on a Mac that doesn't have them installed.

**Answer: yes.** LibreOffice 26.8.3 uses the embedded fonts by itself when it converts to PDF. The app needs no font handling of its own for rendering. It only has to stop reporting embedded fonts as missing (#484), and handle one crash.

## How PowerPoint stores them

From ECMA-376 (`CT_Presentation`, `CT_EmbeddedFontList`) and what LibreOffice writes and reads. No deck saved by PowerPoint was on hand (see Risks).

- `ppt/presentation.xml` has `embedTrueTypeFonts="1"` on `<p:presentation>` and an `<p:embeddedFontLst>`. Each `<p:embeddedFont>` names a `typeface` and points to up to four parts (`regular`, `bold`, `italic`, `boldItalic`) through font relationships (`…/relationships/font`).
- The parts are `ppt/fonts/*.fntdata`, content type `application/x-fontdata`. They are **Embedded OpenType (EOT)** files: a header with names and the embedding flags, then the font. The header's flags can say the font is compressed with MicroType Express (MTX) or XOR-encrypted with 0x50.
- The issue guessed that the fonts are obfuscated with a GUID key (ECMA-376 Part 1 §17.8.1). That is Word's `.odttf` scheme, keyed by `w:fontKey`. PresentationML has no font key, and .pptx doesn't use that scheme.

## What was tested

`embedfonts.py make` builds one-slide decks with synthetic text in **Lobster** (SIL OFL, `brew fetch --cask font-lobster` downloads the .ttf without installing it). Lobster is not installed on this Mac. Each deck also has an Arial line as a control. Every deck was converted the way the app converts (`core/deck/deckconvert.cpp`): a fresh `-env:UserInstallation` profile per run, `FONTCONFIG_FILE` pointing at `fonts.conf`. The PDF's `/BaseFont` entries and a rendered page show which font was drawn.

```sh
python3 -m venv /tmp/embedfonts-venv && /tmp/embedfonts-venv/bin/pip install python-pptx fonttools
/tmp/embedfonts-venv/bin/python3 embedfonts.py make "$(brew --cache --cask font-lobster)" decks/lobster-eot.pptx [--format …] [--fstype …] [--no-flag]
FONTCONFIG_FILE=$PWD/fonts.conf /Applications/LibreOffice.app/Contents/MacOS/soffice --headless --norestore \
  -env:UserInstallation=file://$(mktemp -d)/lo-profile --convert-to pdf --outdir out decks/lobster-eot.pptx
grep -a -o '/BaseFont */[A-Za-z0-9+_-]*' out/lobster-eot.pdf | sort -u
```

| Deck (`make` options) | Drawn in |
|---|---|
| `--format none` (nothing embedded) | Helvetica Neue (the fallback) |
| default: EOT 2.2, uncompressed, `embedTrueTypeFonts="1"` | **Lobster** |
| `--format eot21` (EOT 2.1) | **Lobster** |
| `--format eot-xor` (XOR-encrypted EOT) | **Lobster** |
| `--no-flag` (EOT and the list, without `embedTrueTypeFonts`) | Helvetica Neue: LibreOffice ignores the list |
| `--format ttf` (a bare TrueType file as the part) | Helvetica Neue: the part must be EOT |
| `--fstype 2`, `4`, `8`, `0x100` (see Licences) | **Lobster** in every case |
| `--format eot-mtxflag` (MTX flag on data that isn't MTX) | **LibreOffice crashes**: `Assertion failed: (pos == t->out_len), function Decode, file lzcomp.c`, then signal 6. No PDF. |

LibreOffice itself also writes this format. An .odp with `EmbedFonts` set to true, converted to .pptx, came out as uncompressed EOT 2.2 parts with `embedTrueTypeFonts="1"`, and that deck converted back with Lobster drawn.

Nothing is installed for the user. LibreOffice unpacks the fonts into `<profile>/user/temp/embeddedfonts/` and registers them with its own process only. After each run that folder was empty, and `~/Library/Fonts`, `/Library/Fonts` and `fc-list` had no Lobster. The app already gives every conversion its own profile inside the work folder, so the fonts can't reach another deck.

## The questions

1. **Does LibreOffice use the embedded fonts? Yes,** when the deck sets `embedTrueTypeFonts="1"` and the parts are EOT. The spec puts both in a deck saved with embedded fonts, so PowerPoint should set both; not checked against a PowerPoint deck (see Risks). The `lzcomp.c` assertion shows LibreOffice includes an MTX decoder (from libeot), so it should also read MTX-compressed EOT. That is untested: no tool here writes real MTX.
2. **Could the app give LibreOffice the fonts itself? Yes, but it doesn't need to.** `embedfonts.py extract` unwraps the EOT to a .ttf. With that folder added as a `<dir>` in the run's fonts config, the `--no-flag` deck, which LibreOffice ignores by itself, drew in Lobster. That is a fallback if a LibreOffice version stops reading embedded fonts. It would mean the app parsing EOT, and decoding MTX for compressed fonts. Not worth building now.
3. **#484's missing-font report.** `checkFonts` (`core/deck/deckfonts.cpp`) compares the deck's fonts only with the installed ones. A font that is embedded but not installed is reported as "missing, LibreOffice replaced it", which is now wrong. The report should read `<p:embeddedFontLst>` from `ppt/presentation.xml`, only when `embedTrueTypeFonts="1"`, and leave those typefaces out of `missing`. In the decks tested, the list's typeface is the name the slides use. Compare with `key()` in `core/deck/deckfonts.cpp`, as `resolveFont` does, rather than with a second comparison. Whether PowerPoint keeps "Family Style" names such as "Open Sans Semibold" in the list is not checked.
4. **Licences.** A font's OS/2 `fsType` says what embedding it allows: 0 installable, 0x2 restricted (must not be embedded), 0x4 preview and print (show and print only, no editing), 0x8 editable (may be loaded temporarily for editing), 0x100 no subsetting, 0x200 bitmap only. LibreOffice ignores these when it imports a deck. It drew Lobster even with fsType 0x2. The app only shows the slides, which every flag except 0x2 allows. It uses the font only for that conversion and never installs it or copies it out. Microsoft's documentation says PowerPoint won't embed a restricted font (not checked here), so a 0x2 font in a deck most likely came from some other tool. Recommendation: render with what LibreOffice reads, and add no licence logic. The app must never install, copy or reuse an embedded font outside that conversion's work folder.

## Risks

- **A broken embedded font crashes the conversion.** An EOT flagged as MTX whose data doesn't decode makes `soffice` abort (an assertion left on in the release build). The import fails with "LibreOffice crashed while converting…", so the whole deck is lost, not just the font. The app already converts a copy of the deck in its work folder. On a crash it can remove `embedTrueTypeFonts` from that copy's `presentation.xml`, convert once more, and report the embedded fonts as missing. Not reported upstream yet.
- **Untested:** a deck saved by PowerPoint itself (none on hand, and PowerPoint isn't installed here). That is the check that settles MTX. Also untested: decks that embed only some styles (`regular` only, slides in bold), an embedded font that is also installed in another version, and old `.ppt` decks, whose embedded fonts may not survive LibreOffice's `.ppt` to `.pptx` step.

## Recommendation

Build it, small: #518. The missing-font report leaves out fonts the deck embeds, and a crash on a deck with embedded fonts retries once without them. Rendering needs no change. Before closing that issue, check one deck saved by PowerPoint with "Embed fonts in the file".
