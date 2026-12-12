#pragma once

#include "deck/deckfonts.h"

#include <QList>
#include <QStringList>

#include <atomic>

namespace visualis {

// The font faces a deck can be drawn with (#484), for checkFonts. On macOS, the faces in the
// font files in `folders` (libreOfficeFontFolders) and the folders inside them, read with
// CoreText: the fonts LibreOffice's fontconfig finds, which aren't quite the fonts the Mac's
// own apps see. Elsewhere LibreOffice uses the system's fontconfig, so the faces are the
// system's fonts and `folders` isn't used. Reads hundreds of files, which took 1.7 s on the dev
// Mac, so call it off the GUI thread. Setting `cancel` stops it early with the faces read so far.
QList<FontFace> installedFontFaces(const QStringList &folders, const std::atomic_bool *cancel = nullptr);

} // namespace visualis
