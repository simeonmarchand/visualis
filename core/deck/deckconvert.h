#pragma once

#include <QByteArray>
#include <QString>

#include <atomic>

namespace visualis {

// Why a deck didn't become slide images (#343). The UI words them from `error` (#348).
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

// A cold first launch after LibreOffice is installed or updated took 108 s on the dev Mac
// (docs/benchmarks/2026-12-12-deck-conversion.md); a usual 40-slide deck takes a few seconds.
inline constexpr int kDeckConversionTimeoutMs = 300 * 1000;

// Whether the file's extension is one LibreOffice is given to convert: PowerPoint, Keynote, and
// OpenDocument presentations.
bool isDeckFile(const QString &fileName);

// A fontconfig file that lets headless LibreOffice on macOS find the Mac's fonts, which it
// otherwise can't see, and LibreOffice's own (spike P4, Finding 1). A font the Mac lacks falls back
// to Helvetica Neue rather than whatever fontconfig sorts first (Finding 2). Fontconfig keeps its
// cache in `cacheFolder`.
QByteArray libreOfficeFontsConfig(const QString &soffice, const QString &cacheFolder);

struct PdfOptions {
    int timeoutMs = kDeckConversionTimeoutMs;
    QString fontCacheFolder;   // for libreOfficeFontsConfig; used on macOS only
};

struct PdfConversion {
    QString pdf;   // absolute, inside the work folder; empty unless ok()
    DeckFailure failure = DeckFailure::None;
    QString error;   // for the operator
    bool ok() const { return failure == DeckFailure::None; }
};

// Converts `deck` to PDF with LibreOffice's `soffice`. Everything it writes goes in
// `workFolder`, which must exist and be empty: a copy of the deck (so nothing is written beside
// the original), a LibreOffice profile of its own (so it never collides with an open
// LibreOffice), the fonts config, and the PDF. Blocks for seconds, so call it off the GUI
// thread. Setting `cancel` stops LibreOffice.
PdfConversion convertToPdf(const QString &soffice, const QString &deck, const QString &workFolder,
                           const PdfOptions &options, const std::atomic_bool *cancel = nullptr);

} // namespace visualis
