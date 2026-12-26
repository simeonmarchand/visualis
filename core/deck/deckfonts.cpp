#include "deck/deckfonts.h"

#include "deck/pptxpackage.h"
#include "deck/zipreader.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
#include <QXmlStreamReader>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace visualis {

namespace {

// DrawingML's namespace, and its name in decks saved as "Strict Open XML".
bool isDrawingMl(QStringView uri)
{
    return uri == QLatin1String("http://schemas.openxmlformats.org/drawingml/2006/main")
           || uri == QLatin1String("http://purl.oclc.org/ooxml/drawingml/main");
}

// `<a:latin>`, `<a:ea>` and `<a:cs>` name a run's Latin, East Asian and complex-script fonts.
bool isTypefaceElement(QStringView name)
{
    return name == QLatin1String("latin") || name == QLatin1String("ea") || name == QLatin1String("cs");
}

QString typeface(const QXmlStreamReader &xml)
{
    return xml.attributes().value(QLatin1String("typeface")).trimmed().toString();
}

// The typefaces a slide, layout or master names, in `<a:latin|ea|cs typeface=…>`.
QStringList typefaces(const QString &part)
{
    QStringList faces;
    QXmlStreamReader xml(part);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || !isDrawingMl(xml.namespaceUri()))
            continue;
        if (isTypefaceElement(xml.name()))
            faces << typeface(xml);
    }
    return faces;
}

// A theme's major and minor fonts, keyed by the names that refer to them. The major font is for
// headings and the minor font is for body text. "+mj-lt" is the major Latin font, and "+mn-ea"
// is the minor East Asian one. This leaves out per-script fallbacks, `<a:font script=…>`,
// because PowerPoint uses them only for text in that script.
QHash<QString, QString> themeFonts(const QString &theme)
{
    QHash<QString, QString> fonts;
    QXmlStreamReader xml(theme);
    QString prefix;
    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        if (!isDrawingMl(xml.namespaceUri()))
            continue;
        const QStringView name = xml.name();
        if (name == QLatin1String("majorFont") || name == QLatin1String("minorFont")) {
            prefix = token == QXmlStreamReader::StartElement
                         ? (name == QLatin1String("majorFont") ? QStringLiteral("+mj-") : QStringLiteral("+mn-"))
                         : QString();
        } else if (token == QXmlStreamReader::StartElement && !prefix.isEmpty() && isTypefaceElement(name)) {
            const QString script = name == QLatin1String("latin") ? QStringLiteral("lt") : name.toString();
            fonts.insert(prefix + script, typeface(xml));
        }
    }
    return fonts;
}

} // namespace

QStringList fontsIn(PptxPackage &package)
{
    // Each slide, layout and master, with the theme that its "+mj-lt" and similar names refer to.
    static const QRegularExpression slidePart(QStringLiteral(R"(^ppt/slides/slide\d+\.xml$)"));
    QMap<QString, QString> themeOf;
    for (const QString &part : package.parts()) {
        if (!slidePart.match(part).hasMatch())
            continue;
        const QString layout = package.related(part, QStringLiteral("slideLayout"));
        const QString master = package.related(layout, QStringLiteral("slideMaster"));
        const QString theme = package.related(master, QStringLiteral("theme"));
        for (const QString &read : {part, layout, master}) {
            if (!read.isEmpty())
                themeOf.insert(read, theme);
        }
    }

    QHash<QString, QHash<QString, QString>> themes;
    QMap<QString, QString> fonts;   // by lower-case name, so each font is listed once
    for (auto it = themeOf.cbegin(); it != themeOf.cend(); ++it) {
        if (!themes.contains(it.value()))
            themes.insert(it.value(), themeFonts(package.read(it.value())));
        const QHash<QString, QString> &theme = themes[it.value()];
        for (QString face : typefaces(package.read(it.key()))) {
            if (face.startsWith('+'))
                face = theme.value(face);
            if (!face.isEmpty())
                fonts.insert(face.toLower(), face);
        }
    }
    return fonts.values();
}

DeckFontsRead readDeckFonts(const QString &pptx, const std::atomic_bool *cancel, qint64 maxBytesRead)
{
    PptxPackage package(pptx, cancel, maxBytesRead);
    const QStringList fonts = fontsIn(package);
    if (const QString error = package.error(); !error.isEmpty())
        return {{}, error};
    return {fonts, QString()};
}

namespace {

// Fontconfig and the resolver both treat "Open Sans", "open sans" and "OpenSans" as one name.
// Fontconfig keeps other punctuation and other spaces, so "Open-Sans" is another name to both.
QString key(QStringView name)
{
    QString key;
    for (const QChar c : name) {
        if (c != u' ')
            key += c.toLower();
    }
    return key;
}

// A style name to compare: fontconfig never sees the style part of a deck's font name, so
// "Semi-Bold" can be "SemiBold" too.
QString styleKey(QStringView style)
{
    return key(style).remove(u'-');
}

// Returns the face a bare family name means, which is the upright face with the weight nearest
// regular. `family` must not be empty.
FontFace regularFace(const QList<const FontFace *> &family)
{
    const auto distance = [](const FontFace *face) { return std::abs(face->weight - 400) + (face->italic ? 1000 : 0); };
    return **std::min_element(family.cbegin(), family.cend(),
                              [&](const FontFace *a, const FontFace *b) { return distance(a) < distance(b); });
}

// Reads a style name such as "semibolditalic", after key(), as {weight, italic}. Returns
// nothing when a word in it isn't a weight or a slant.
std::optional<std::pair<int, bool>> weightAndSlant(QStringView style)
{
    struct Word {
        QLatin1StringView text;
        int weight = 0;   // 0 for a slant word
        bool italic = false;
    };
    // Match longer words first, so "semibold" isn't read as "semi" and "bold".
    static const QList<Word> kWords{
        {QLatin1StringView("extralight"), 200}, {QLatin1StringView("ultralight"), 200}, {QLatin1StringView("semibold"), 600},
        {QLatin1StringView("demibold"), 600},   {QLatin1StringView("extrabold"), 800},  {QLatin1StringView("ultrabold"), 800},
        {QLatin1StringView("hairline"), 100},   {QLatin1StringView("regular"), 400},    {QLatin1StringView("normal"), 400},
        {QLatin1StringView("medium"), 500},     {QLatin1StringView("light"), 300},      {QLatin1StringView("heavy"), 800},
        {QLatin1StringView("black"), 900},      {QLatin1StringView("roman"), 400},      {QLatin1StringView("thin"), 100},
        {QLatin1StringView("bold"), 700},       {QLatin1StringView("oblique"), 0, true}, {QLatin1StringView("italic"), 0, true},
    };
    int weight = 0;   // none named yet
    bool italic = false;
    while (!style.isEmpty()) {
        const auto word = std::find_if(kWords.cbegin(), kWords.cend(), [&](const Word &w) { return style.startsWith(w.text); });
        if (word == kWords.cend())
            return std::nullopt;
        if (word->italic)
            italic = true;
        else if (weight == 0)
            weight = word->weight;
        else
            return std::nullopt;   // two weights
        style = style.sliced(word->text.size());
    }
    return std::pair(weight == 0 ? 400 : weight, italic);
}

} // namespace

std::optional<FontFace> resolveFont(const QString &name, const QList<FontFace> &installed)
{
    const auto familyNamed = [&](QStringView family) {
        const QString wanted = key(family);
        QList<const FontFace *> faces;
        for (const FontFace &face : installed) {
            if (key(face.family) == wanted)
                faces << &face;
        }
        return faces;
    };
    if (const QList<const FontFace *> family = familyNamed(name); !family.isEmpty())
        return regularFace(family);

    // For "Open Sans Semibold Italic", take the longest installed family that starts the name
    // and ends at a word break, then read the rest as its style.
    const QStringList words = name.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (qsizetype familyWords = words.size() - 1; familyWords > 0; --familyWords) {
        const QList<const FontFace *> family = familyNamed(words.first(familyWords).join(QLatin1Char(' ')));
        if (family.isEmpty())
            continue;
        const QString style = styleKey(words.sliced(familyWords).join(QString()));
        for (const FontFace *face : family) {
            if (styleKey(face->style) == style)
                return *face;
        }
        if (const auto wanted = weightAndSlant(style)) {
            for (const FontFace *face : family) {
                if (face->weight == wanted->first && face->italic == wanted->second)
                    return *face;
            }
        }
        return std::nullopt;
    }
    return std::nullopt;
}

namespace {

// Offsets in an Embedded OpenType header (W3C EOT submission, 2008). Fields are little-endian.
namespace eot {
constexpr int kVersion = 8;
constexpr int kFlags = 12;
constexpr int kMagicNumber = 34;
constexpr int kFamilyNameSize = 82;   // then FamilyName, and the other names, each after 2 bytes of padding
constexpr quint16 kMagic = 0x504C;
constexpr quint32 kCompressed = 0x4;   // TTEMBED_TTCOMPRESSED: MicroType Express
} // namespace eot

// Returns the family name and full name in the EOT header at the start of `bytes`. Returns
// nothing when `bytes` doesn't start with an EOT that LibreOffice 26.8 is known to draw. That
// EOT must be version 1.0, 2.1 or 2.2, must not be compressed with MicroType Express (untested
// in spike #516), and must have all four of its names within `bytes`. LibreOffice ignores a
// bare TrueType part.
std::optional<QStringList> eotNames(const QByteArray &bytes)
{
    const auto u16 = [&](qsizetype at) { return qFromLittleEndian<quint16>(bytes.constData() + at); };
    const auto u32 = [&](qsizetype at) { return qFromLittleEndian<quint32>(bytes.constData() + at); };
    if (bytes.size() < eot::kFamilyNameSize || u16(eot::kMagicNumber) != eot::kMagic)
        return std::nullopt;
    if (const quint32 version = u32(eot::kVersion); version != 0x00010000 && version != 0x00020001 && version != 0x00020002)
        return std::nullopt;
    if (u32(eot::kFlags) & eot::kCompressed)
        return std::nullopt;
    QStringList names;   // family, style, version and full name, each UTF-16LE
    for (qsizetype at = eot::kFamilyNameSize; names.size() < 4; at += 2) {   // skip the padding
        if (at + 2 > bytes.size())
            return std::nullopt;
        const quint16 size = u16(at);
        at += 2;
        if (at + size > bytes.size())
            return std::nullopt;
        QString name;
        for (qsizetype c = at; c + 1 < at + size; c += 2)
            name += QChar(u16(c));
        while (name.endsWith(QChar(0)))
            name.chop(1);
        names << name;
        at += size;
    }
    return QStringList{names.at(0), names.at(3)};
}

} // namespace

EmbeddedFonts embeddedFontsIn(PptxPackage &package)
{
    const QString presentation = package.presentation();
    if (presentation.isEmpty())
        return {};
    bool flagged = false;
    struct Entry {
        QString typeface;
        QStringList parts;   // by relationship id
    };
    QList<Entry> entries;   // one per `<p:embeddedFont>`
    bool inEntry = false;
    QXmlStreamReader xml(package.read(presentation));
    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        if (!isPresentationMl(xml.namespaceUri()))
            continue;
        const QStringView name = xml.name();
        if (name == QLatin1String("embeddedFont")) {
            inEntry = token == QXmlStreamReader::StartElement;
            if (inEntry)
                entries.append(Entry());
        }
        if (token != QXmlStreamReader::StartElement)
            continue;
        if (name == QLatin1String("presentation")) {
            const QStringView flag = xml.attributes().value(QLatin1String("embedTrueTypeFonts"));
            flagged = flag == QLatin1String("1") || flag == QLatin1String("true");
        } else if (inEntry && name == QLatin1String("font")) {
            entries.last().typeface = xml.attributes().value(QLatin1String("typeface")).toString();
        } else if (inEntry && (name == QLatin1String("regular") || name == QLatin1String("bold") || name == QLatin1String("italic")
                               || name == QLatin1String("boldItalic"))) {
            QString id;   // r:id; a part with none can't be found
            for (const QXmlStreamAttribute &a : xml.attributes()) {
                if (a.name() == QLatin1String("id") && isOfficeRelationships(a.namespaceUri()))
                    id = a.value().toString();
            }
            entries.last().parts << id;
        }
    }
    // LibreOffice can't open a deck whose presentation part is malformed, so nothing in it counts.
    if (xml.hasError() || !flagged || entries.isEmpty())
        return {};

    EmbeddedFonts embedded{true, {}};
    const QHash<QString, QString> targets = package.relationshipTargets(presentation);
    for (const Entry &entry : std::as_const(entries)) {
        QStringList names;
        if (!entry.typeface.isEmpty())
            names << entry.typeface;
        bool drawn = !entry.parts.isEmpty();
        for (const QString &id : entry.parts) {
            // A relationship with no Id is stored under "", so a part with no r:id would find it.
            const QString part = id.isEmpty() ? QString() : targets.value(id);
            const std::optional<QStringList> header = part.isEmpty() ? std::nullopt
                                                                     : eotNames(package.readStart(part, kMaxEmbeddedFontHeaderBytes));
            if (!header) {
                drawn = false;
                break;
            }
            names << *header;
        }
        if (drawn)
            embedded.names << names;
    }
    return embedded;
}

bool dropEmbeddedFonts(const QString &pptx)
{
    const QString presentation = PptxPackage(pptx, nullptr).presentation();
    if (presentation.isEmpty())
        return false;
    // Latin-1 keeps every byte, and UTF-8 encodes the markup as ASCII. A UTF-16 part doesn't match.
    const QString xml = QString::fromLatin1(ZipReader(pptx).read(presentation, PptxPackage::kMaxPartBytes));
    static const QRegularExpression root(QStringLiteral(R"(<(?:[\w.-]+:)?presentation\b(?:[^>"']|"[^"]*"|'[^']*')*>)"));
    static const QRegularExpression flag(QStringLiteral(R"(\s+embedTrueTypeFonts\s*=\s*(?:"[^"]*"|'[^']*'))"));
    const QRegularExpressionMatch tag = root.match(xml);
    if (!tag.hasMatch())
        return false;
    QString newTag = tag.captured();
    if (newTag.remove(flag).size() == tag.capturedLength())
        return false;
    const QString without = xml.left(tag.capturedStart()) + newTag + xml.mid(tag.capturedEnd());
    return replaceZipEntry(pptx, presentation, without.toLatin1()).isEmpty();
}

FontCheck checkFonts(const QStringList &names, const QList<FontFace> &installed, const QStringList &embedded)
{
    QSet<QString> embeddedKeys;
    for (const QString &name : embedded)
        embeddedKeys.insert(key(name));
    FontCheck check;
    for (const QString &name : names) {
        const std::optional<FontFace> face = resolveFont(name, installed);
        if (!face) {
            if (!embeddedKeys.contains(key(name)))
                check.missing << name;
        } else if (key(name) != key(face->family)) {
            check.rules << FontRule{name, *face};
        }
    }
    return check;
}

} // namespace visualis
