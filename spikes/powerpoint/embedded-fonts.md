# Embedded fonts in .pptx (#516)

PowerPoint can save a deck's fonts inside the .pptx with "Embed fonts in the file". The question was whether the LibreOffice the app finds (#342) draws the slides with those fonts, so a deck renders right on a Mac that doesn't have them installed.

**The answer is yes.** LibreOffice 26.8.3 uses the embedded fonts by itself when it converts to PDF. The app needs no font handling of its own for rendering. It only has to stop reporting embedded fonts as missing (#484) and handle one crash.

## How PowerPoint stores them

This section comes from ECMA-376 (`CT_Presentation`, `CT_EmbeddedFontList`) and from what LibreOffice writes and reads. No deck saved by PowerPoint was on hand (see Risks).

- `ppt/presentation.xml` has `embedTrueTypeFonts="1"` on `<p:presentation>` and an `<p:embeddedFontLst>`. Each `<p:embeddedFont>` names a `typeface` and points to up to four parts (`regular`, `bold`, `italic`, `boldItalic`) through font relationships (`…/relationships/font`).
- The parts are `ppt/fonts/*.fntdata`, content type `application/x-fontdata`. They are Embedded OpenType (EOT) files. Each file has a header with names and the embedding flags, then the font. The header's flags can say the font is compressed with MicroType Express (MTX) or XOR-encrypted with 0x50.
- The issue guessed that the fonts are obfuscated with a GUID key (ECMA-376 Part 1 §17.8.1). That is Word's `.odttf` scheme, keyed by `w:fontKey`. PresentationML has no font key, and .pptx doesn't use that scheme.

## What was tested

`embedfonts.py make` builds one-slide decks with synthetic text in Lobster, an SIL OFL font. `brew fetch --cask font-lobster` downloads its .ttf without installing it. Lobster is not installed on this Mac. Each deck also has an Arial line as a control. Every deck was converted the way the app converts in `core/deck/deckconvert.cpp`: a fresh `-env:UserInstallation` profile per run, and `FONTCONFIG_FILE` pointing at `fonts.conf`. The PDF's `/BaseFont` entries and a rendered page show which font was drawn.

```sh
python3 -m venv /tmp/embedfonts-venv && /tmp/embedfonts-venv/bin/pip install python-pptx fonttools
/tmp/embedfonts-venv/bin/python3 embedfonts.py make "$(brew --cache --cask font-lobster)" decks/lobster-eot.pptx [--format …] [--fstype …] [--no-flag]
FONTCONFIG_FILE=$PWD/fonts.conf /Applications/LibreOffice.app/Contents/MacOS/soffice --headless --norestore \
  -env:UserInstallation=file://$(mktemp -d)/lo-profile --convert-to pdf --outdir out decks/lobster-eot.pptx
grep -a -o '/BaseFont */[A-Za-z0-9+_-]*' out/lobster-eot.pdf | sort -u
```

| Deck (`make` options) | Drawn in |
|---|---|
| `--format none` (nothing embedded) | Helvetica Neue, the fallback |
| default: EOT 2.2, uncompressed, `embedTrueTypeFonts="1"` | **Lobster** |
| `--format eot21` (EOT 2.1) | **Lobster** |
| `--format eot-xor` (XOR-encrypted EOT) | **Lobster** |
| `--no-flag` (EOT and the list, without `embedTrueTypeFonts`) | Helvetica Neue. LibreOffice ignores the list. |
| `--format ttf` (a bare TrueType file as the part) | Helvetica Neue. The part must be EOT. |
| `--fstype 2`, `4`, `8`, `0x100` (see Licences) | **Lobster** in every case |
| `--format eot-mtxflag` (MTX flag on data that isn't MTX) | **LibreOffice crashes** with `Assertion failed: (pos == t->out_len), function Decode, file lzcomp.c`, then signal 6, and writes no PDF. |

LibreOffice also writes this format. Converting an .odp with `EmbedFonts` set to true to .pptx gave uncompressed EOT 2.2 parts with `embedTrueTypeFonts="1"`. Converting that .pptx to PDF drew Lobster.

Nothing is installed for the user. LibreOffice unpacks the fonts into `<profile>/user/temp/embeddedfonts/` and registers them with its own process only. After each run that folder was empty, and `~/Library/Fonts`, `/Library/Fonts` and `fc-list` had no Lobster. The app already gives every conversion its own profile inside the work folder, so the fonts can't reach another deck.

## The questions

1. **Does LibreOffice use the embedded fonts? Yes,** when the deck sets `embedTrueTypeFonts="1"` and the parts are EOT. The spec puts both in a deck saved with embedded fonts. Whether PowerPoint sets both is not checked against a PowerPoint deck (see Risks). The `lzcomp.c` assertion shows that LibreOffice includes libeot's MTX decoder, so it may also read MTX-compressed EOT. No tool here writes real MTX, so this is untested.
2. **Could the app give LibreOffice the fonts itself? Yes, but it doesn't need to.** `embedfonts.py extract` unwraps the EOT to a .ttf. LibreOffice ignores the list in the `--no-flag` deck. Adding the extracted folder as a `<dir>` in the run's fonts config made that deck draw in Lobster. That is a fallback if a LibreOffice version stops reading embedded fonts. The app would then have to parse EOT and decode MTX for compressed fonts. It is not worth building now.
3. **#484's missing-font report.** `checkFonts` in `core/deck/deckfonts.cpp` compares the deck's fonts only with the installed ones. It reports a font that is embedded but not installed as "missing, LibreOffice replaced it", which is now wrong. The report should read `<p:embeddedFontLst>` from `ppt/presentation.xml`, only when `embedTrueTypeFonts="1"`, and leave those typefaces out of `missing`. In the decks tested, the list's typeface is the name the slides use. Compare with `key()` in `core/deck/deckfonts.cpp`, as `resolveFont` does, rather than with a second comparison. Whether PowerPoint keeps "Family Style" names such as "Open Sans Semibold" in the list is not checked.
4. **Licences.** A font's OS/2 `fsType` says what embedding it allows: 0 installable; 0x2 restricted, must not be embedded; 0x4 preview and print, show and print only with no editing; 0x8 editable, may be loaded temporarily for editing; 0x100 no subsetting; 0x200 bitmap only. LibreOffice ignores these flags when it imports a deck. It drew Lobster even with fsType 0x2. The app only shows the slides, which every flag except 0x2 allows. It uses the font only for that conversion and never installs it or copies it out. Microsoft's documentation says PowerPoint won't embed a restricted font. This was not checked here. A 0x2 font in a deck therefore probably came from another tool. The app should render with what LibreOffice reads and add no licence logic. The app must never install, copy or reuse an embedded font outside that conversion's work folder.

## Risks

- **A broken embedded font crashes the conversion.** An EOT flagged as MTX whose data doesn't decode makes `soffice` abort. The release build leaves that assertion on. The import fails with "LibreOffice crashed while converting…", so one broken font loses the whole deck. The app already converts a copy of the deck in its work folder. On a crash it can remove `embedTrueTypeFonts` from that copy's `presentation.xml`, convert once more, and report the embedded fonts as missing. The crash is not reported upstream yet.
- **Untested:** a deck saved by PowerPoint itself. No such deck is on hand, and PowerPoint isn't installed here. That deck is the check that settles MTX. Also untested: decks that embed only some styles, such as a `regular` part with bold text on the slides; an embedded font that is also installed in another version; and old `.ppt` decks, whose embedded fonts may not survive LibreOffice's conversion from `.ppt` to `.pptx`.

## Recommendation

Build #518 and keep it small. The missing-font report leaves out fonts the deck embeds, and a crash on a deck with embedded fonts retries once without them. Rendering needs no change. Before closing #518, check one deck saved by PowerPoint with "Embed fonts in the file".
