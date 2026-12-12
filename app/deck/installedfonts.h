#pragma once

#include "deck/deckfonts.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// The font faces the LibreOffice at `soffice` can draw a deck with (#484), for checkFonts. On
// macOS, fontFacesIn(libreOfficeFontFolders(soffice)): the fonts LibreOffice's fontconfig finds,
// which aren't quite the fonts the Mac's own apps see. Elsewhere LibreOffice uses the system's
// fontconfig, so the faces are the system's fonts. Setting `cancel` stops it early with the faces
// read so far. Call it off the GUI thread.
QList<FontFace> installedFontFaces(const QString &soffice, const std::atomic_bool *cancel = nullptr);

#ifdef Q_OS_MACOS
// The faces in the font files in `folders` and the folders inside them, read with CoreText.
// Reads hundreds of files on a Mac (docs/benchmarks/2026-12-12-deck-font-check.md).
QList<FontFace> fontFacesIn(const QStringList &folders, const std::atomic_bool *cancel = nullptr);
#endif

} // namespace visualis
