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

// One installed font: a family and one of its styles, as the font file names them.
struct FontFace {
    QString family;   // "Open Sans"
    QString style;    // "SemiBold Italic"
    int weight = 400;   // 100 (thin) to 900 (black), as CSS counts
    bool italic = false;

    bool operator==(const FontFace &) const = default;
};

// The installed face a deck's font name means, or nothing when it isn't installed. Decks name
// fonts as "Family Style" ("Open Sans Semibold"), but font files name the family and the style
// apart (spike P4, Finding 5). The same answer decides both the missing-fonts warning and the
// face LibreOffice draws with (libreOfficeFontsConfig), so the warning never disagrees with the
// slides. Names are compared without regard to case, spaces or hyphens.
std::optional<FontFace> resolveFont(const QString &name, const QList<FontFace> &installed);

// A deck's font name and the installed face it resolved to, when the name isn't the family's.
struct FontRule {
    QString name;   // "Open Sans Semibold"
    FontFace face;
};

struct FontCheck {
    QStringList missing;     // in the order given
    QList<FontRule> rules;   // for libreOfficeFontsConfig
};

// Resolves each of a deck's fonts with resolveFont.
FontCheck checkFonts(const QStringList &names, const QList<FontFace> &installed);

} // namespace visualis
