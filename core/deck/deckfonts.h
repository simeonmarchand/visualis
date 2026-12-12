#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace visualis {

struct DeckFontsRead {
    QStringList fonts;   // sorted; each name once, whatever its case
    QString error;       // empty when the deck could be read
};

// The fonts a .pptx asks for (#484): the `<a:latin|ea|cs typeface=…>` of each slide, and of
// the layout, master and theme it uses. "+mj-lt", "+mn-ea" and the like name the theme's
// major and minor fonts, and are read from the theme of that slide's master. Layouts and
// masters no slide uses aren't read, nor are notes, charts or SmartArt.
DeckFontsRead readDeckFonts(const QString &pptx);

} // namespace visualis
