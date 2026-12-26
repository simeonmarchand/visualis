#pragma once

#include "deck/deckfonts.h"
#include "deck/decknotes.h"

#include <QByteArray>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Why a deck didn't become slide images (#343). The UI builds its message from `error` (#348).
enum class DeckFailure {
    None,
    NoConverter,       // no LibreOffice installed
    NotADeck,          // a file kind LibreOffice isn't given, or a folder with no slide images
    Unreadable,        // the file is missing, or LibreOffice couldn't open it
    ConverterFailed,   // LibreOffice couldn't start, crashed, or exited with an error
    TimedOut,
    Cancelled,
    TooManyPages,
    RenderFailed,      // the PDF couldn't be read or drawn
    StoreFailed,       // a slide image couldn't be written to the media folder
};

// One cold first launch of LibreOffice took 108 s on the dev Mac
// (docs/benchmarks/2026-12-12-deck-conversion.md). A usual 40-slide deck takes a few seconds.
inline constexpr int kDeckConversionTimeoutMs = 300 * 1000;

// Whether the file's extension is one LibreOffice is given to convert: PowerPoint, Keynote, and
// OpenDocument presentations.
bool isDeckFile(const QString &fileName);
// Those extensions, in lower case and without the dot.
const QStringList &deckExtensions();
// Whether the file's extension is .pdf. The importer draws a PDF from PowerPoint, Keynote or Google
// Slides as it is, with no converter (#344).
bool isPdfFile(const QString &fileName);
// The files a presentation item is made from: decks and PDFs. Extensions are lower case,
// without the dot.
const QStringList &presentationExtensions();
bool isPresentationFile(const QString &fileName);

// What a presentation item is made from.
enum class DeckKind {
    None,          // nothing the importer takes
    Deck,          // converted by LibreOffice
    Pdf,           // drawn as it is (#344)
    SlideImages,   // a folder of PNG or JPEG slides, drawn as they are (#515)
};
// The kind of `path`, given whether it's a folder. A file is a deck or PDF by its extension. A
// folder is a folder of slide images. A folder named like a deck or PDF, such as a Keynote
// package, is None.
DeckKind deckKindOf(const QString &path, bool isFolder);

// The font folders headless LibreOffice on macOS draws with: the Mac's font folders and
// LibreOffice's own. libreOfficeFontsConfig points LibreOffice at them. The missing-fonts
// check in installedfonts.h reads the fonts in them too, so both see the same fonts.
QStringList libreOfficeFontFolders(const QString &soffice);

// Whether convertToPdf checks the fonts of a deck with this file name: PowerPoint decks only.
bool fontsAreChecked(const QString &fileName);

// A fontconfig file that lets headless LibreOffice on macOS find the fonts in
// libreOfficeFontFolders. Without this file, LibreOffice can't find the Mac's fonts (spike P4,
// Finding 1). Each of `rules` maps a deck's "Family Style" name to the face resolveFont found
// for it (Finding 5). A font the Mac lacks falls back to Helvetica Neue rather than whatever
// fontconfig sorts first (Finding 2). Fontconfig keeps its cache in `cacheFolder`.
QByteArray libreOfficeFontsConfig(const QString &soffice, const QString &cacheFolder, const QList<FontRule> &rules = {});

// Whether this LibreOffice version is known to draw a .pptx's embedded fonts (#518). That means
// 26.8 and later. Only 26.8.3 was tested (spike #516). An empty or unreadable version isn't known.
bool drawsEmbeddedFonts(const QString &libreOfficeVersion);

struct PdfOptions {
    int timeoutMs = kDeckConversionTimeoutMs;
    QString fontCacheFolder;   // for libreOfficeFontsConfig; used on macOS only
    QList<FontFace> installedFonts;   // for checkFonts (installedfonts.h)
    QString libreOfficeVersion;   // for drawsEmbeddedFonts, as Converter::version gives it
};

// The font check's result (#484), shown to the operator.
struct FontReport {
    QStringList missing;   // fonts the deck uses that aren't installed, which LibreOffice replaced
    QString error;         // why the fonts weren't checked, when they weren't
    QString warning;       // set when LibreOffice drew the deck without its embedded fonts (#518)
};

// The deck's speaker notes (#346), for the stage display.
struct NotesReport {
    QStringList notes;   // one per slide the deck shows, as notesIn reads them
    QString error;       // why they weren't read, when they weren't
    QString warning;     // which slides' notes were cut at the slide-notes limit or couldn't be read
};

struct PdfConversion {
    QString pdf;   // absolute, inside the work folder; empty unless ok()
    DeckFailure failure = DeckFailure::None;
    QString error;   // for the operator
    FontReport fonts;   // once ok()
    NotesReport notes;   // once ok()
    bool ok() const { return failure == DeckFailure::None; }
};

// Converts `deck` to PDF with LibreOffice's `soffice`. Everything it writes goes in
// `workFolder`, which must exist and be empty. It writes a copy of the deck, so it writes
// nothing beside the original. It writes a LibreOffice profile of its own, so it never collides
// with an open LibreOffice. It also writes the fonts config and the PDF.
//
// Before it writes the PDF, it checks the deck's fonts against `options.installedFonts` with
// checkFonts, and it reads each slide's speaker notes with notesIn. LibreOffice first
// converts an old .ppt or .pps to .pptx, so both can read it. It doesn't check Keynote or
// OpenDocument decks, or read their notes. The check only warns, so it never
// fails the conversion. When the check can't run, `fonts.error` says why. Fonts a .pptx embeds
// aren't missing when options.libreOfficeVersion draws them (#518).
//
// When LibreOffice crashes or fails on a .pptx, .pptm or .ppsx that embeds fonts, it converts
// the copy once more without them, and `fonts.warning` says so. A broken embedded font makes
// LibreOffice abort (spike #516). All LibreOffice runs share `options.timeoutMs`. The .pptx run
// of an old .ppt gets at most half of it, which still covers a cold start.
//
// Blocks for seconds, so call it off the GUI thread. Setting `cancel` stops LibreOffice.
PdfConversion convertToPdf(const QString &soffice, const QString &deck, const QString &workFolder,
                           const PdfOptions &options, const std::atomic_bool *cancel = nullptr);

struct ImageOptions {
    QSize size;          // each image is as large as fits in this, in the slide's own shape
    int maxSlides = 0;   // a deck that shows more fails with TooManyPages
};

struct ImageConversion {
    QStringList images;   // absolute PNG paths inside the work folder, in slide order; empty unless ok()
    DeckFailure failure = DeckFailure::None;
    QString error;   // for the operator
    FontReport fonts;   // once ok()
    NotesReport notes;   // once ok()
    bool ok() const { return failure == DeckFailure::None; }
};

// Does what convertToPdf does, but LibreOffice draws each slide to a PNG itself, with no PDF in
// between (#618). `--convert-to png` writes only the first slide, so this runs a macro that
// convertToImages puts in the work folder's LibreOffice profile. Like the PDF, the images leave out
// hidden slides. Macros in the deck itself never run.
ImageConversion convertToImages(const QString &soffice, const QString &deck, const QString &workFolder,
                                const PdfOptions &options, const ImageOptions &images,
                                const std::atomic_bool *cancel = nullptr);

} // namespace visualis
