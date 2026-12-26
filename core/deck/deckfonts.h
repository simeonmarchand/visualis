#pragma once

#include "deck/pptxpackage.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>

namespace visualis {

struct DeckFontsRead {
    QStringList fonts;   // sorted; each name once, whatever its case
    QString error;       // empty when the deck could be read
};

// Returns the fonts a .pptx uses (#484). These are the `<a:latin|ea|cs typeface=…>` of each
// slide and of the layout, master and theme that slide uses. "+mj-lt", "+mn-ea" and similar
// names refer to the theme's major and minor fonts, which come from the theme of that slide's
// master. It skips layouts and masters that no slide uses, and it skips notes, charts and
// SmartArt. Check `deck.error()` afterward. The fonts are complete only when it's empty.
QStringList fontsIn(PptxPackage &deck);

// fontsIn on the deck at `pptx`, with the read's error. Setting `cancel` stops the read. It
// reports a deck whose parts add up to more than `maxBytesRead` as too large, so a crafted deck
// can't keep the import busy for long (#488).
DeckFontsRead readDeckFonts(const QString &pptx, const std::atomic_bool *cancel = nullptr,
                            qint64 maxBytesRead = PptxPackage::kMaxBytesRead);

// The fonts a .pptx embeds (#518), as LibreOffice 26.8 reads them (spike #516). It reads them
// only when `<p:presentation>` sets embedTrueTypeFonts, and only from EOT parts.
struct EmbeddedFonts {
    // Whether presentation.xml sets embedTrueTypeFonts and lists at least one embedded font, so
    // LibreOffice decodes the list's parts when it opens the deck.
    bool listed = false;
    // The names LibreOffice finds the fonts it can draw under: the list's typeface, and the family
    // name and the full name in each EOT header. The typeface can differ from both. One deck lists
    // "Open Sauce Heavy" for a font that calls itself "Open Sauce Black", and LibreOffice 26.8.3
    // draws it (#618). A list entry counts only when it has a part and every part it
    // refers to is an EOT that LibreOffice reads. MicroType Express parts don't count, because
    // they're untested.
    QStringList names;
};

// How many bytes embeddedFontsIn reads from the start of each font part. The header's four names
// must fit in it, so a font whose header runs past it counts as not embedded.
inline constexpr qint64 kMaxEmbeddedFontHeaderBytes = 64 * 1024;

// Reads the deck's embedded-font list and the start of each part it refers to. A font part that
// can't be read, or is past the read budget, leaves that font out without making the package
// report an error. Reading presentation.xml and its relationships counts against the budget like
// any XML part, so check `deck.error()` before calling this when that matters.
EmbeddedFonts embeddedFontsIn(PptxPackage &deck);

// Removes embedTrueTypeFonts from `<p:presentation>` in the .pptx at `pptx`, so LibreOffice
// ignores its embedded fonts (spike #516). The list stays, so the file differs in that one
// attribute. Returns whether it removed it. It doesn't when the deck has no such attribute, its
// presentation part isn't UTF-8, or the zip can't be rewritten (replaceZipEntry). Call it only
// on a copy, because it rewrites the file.
bool dropEmbeddedFonts(const QString &pptx);

// One installed face: a family and one of its styles, as the font file names them.
struct FontFace {
    QString family;   // "Open Sans"
    QString style;    // "SemiBold Italic"
    int weight = 400;   // 100 (thin) to 900 (black), as CSS counts
    bool italic = false;

    bool operator==(const FontFace &) const = default;
};

// Returns the installed face a deck's font name means, or nothing when the font isn't installed.
// Decks name a font as "Family Style", such as "Open Sans Semibold", but font files store the
// family and the style separately (spike P4, Finding 5). This one result decides both the
// missing-fonts warning and the face LibreOffice draws with through libreOfficeFontsConfig,
// so the warning always matches what the slides show. The comparison ignores case and spaces,
// as fontconfig's does.
std::optional<FontFace> resolveFont(const QString &name, const QList<FontFace> &installed);

// A deck's font name and the installed face it resolved to, when the name isn't just the family.
struct FontRule {
    QString name;   // "Open Sans Semibold"
    FontFace face;
};

struct FontCheck {
    QStringList missing;     // in the order given
    QList<FontRule> rules;   // for libreOfficeFontsConfig
};

// Resolves each of a deck's fonts with resolveFont. A font that isn't installed still isn't
// missing when its name matches one of `embedded`. `embedded` holds the names of the fonts
// LibreOffice draws from the deck itself (EmbeddedFonts::names). Names are compared the way
// resolveFont compares them.
FontCheck checkFonts(const QStringList &names, const QList<FontFace> &installed, const QStringList &embedded = {});

} // namespace visualis
