#pragma once

#include "deck/deckfonts.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Why a deck didn't become slide images (#343). The UI builds its message from `error` (#348).
enum class DeckFailure {
    None,
    NoConverter,       // no LibreOffice installed
    NotADeck,          // a file kind LibreOffice isn't given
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

// The folders of fonts headless LibreOffice on macOS draws with: the Mac's font folders and
// LibreOffice's own. libreOfficeFontsConfig points LibreOffice at them, and the missing-fonts
// check reads the fonts in them (installedfonts.h), so both see the same fonts.
QStringList libreOfficeFontFolders(const QString &soffice);

// A fontconfig file that lets headless LibreOffice on macOS find the fonts in
// libreOfficeFontFolders. Without this file, LibreOffice can't find the Mac's fonts (spike P4,
// Finding 1). Each of `rules` sends a deck's "Family Style" name to the face resolveFont found
// for it (Finding 5). A font the Mac lacks falls back to Helvetica Neue rather than whatever
// fontconfig sorts first (Finding 2). Fontconfig keeps its cache in `cacheFolder`.
QByteArray libreOfficeFontsConfig(const QString &soffice, const QString &cacheFolder, const QList<FontRule> &rules = {});

struct PdfOptions {
    int timeoutMs = kDeckConversionTimeoutMs;
    QString fontCacheFolder;   // for libreOfficeFontsConfig; used on macOS only
    QList<FontFace> installedFonts;   // for checkFonts (installedfonts.h)
};

struct PdfConversion {
    QString pdf;   // absolute, inside the work folder; empty unless ok()
    DeckFailure failure = DeckFailure::None;
    QString error;   // for the operator
    // Once ok(): the fonts the deck uses that aren't installed, which LibreOffice replaced
    // (#484). When the fonts couldn't be read, fontCheckError says why.
    QStringList missingFonts;
    QString fontCheckError;
    bool ok() const { return failure == DeckFailure::None; }
};

// Converts `deck` to PDF with LibreOffice's `soffice`. Everything it writes goes in
// `workFolder`, which must exist and be empty. It writes a copy of the deck, so it writes
// nothing beside the original. It writes a LibreOffice profile of its own, so it never collides
// with an open LibreOffice. It also writes the fonts config and the PDF. Before the PDF, it
// checks the deck's fonts against `options.installedFonts` (checkFonts). A deck that isn't
// .pptx goes through LibreOffice to .pptx first, so its fonts can be read. Blocks for seconds,
// so call it off the GUI thread. Setting `cancel` stops LibreOffice.
PdfConversion convertToPdf(const QString &soffice, const QString &deck, const QString &workFolder,
                           const PdfOptions &options, const std::atomic_bool *cancel = nullptr);

} // namespace visualis
