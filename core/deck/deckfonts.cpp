#include "deck/deckfonts.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QXmlStreamReader>
#include <QtEndian>

#include <zlib.h>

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
const QString kRelationships = QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships");

// Larger than any slide's XML. Pictures and videos are parts too, but the reader never reads them.
// The cap holds whatever size the zip states for a part: inflating stops once a part passes it,
// so a damaged or crafted deck can't make the import allocate more (#488).
constexpr qint64 kMaxPartBytes = 16 * 1024 * 1024;

constexpr qint64 kChunkBytes = 64 * 1024;

quint16 u16(const char *at) { return qFromLittleEndian<quint16>(at); }
quint32 u32(const char *at) { return qFromLittleEndian<quint32>(at); }

// A .pptx is a zip. QZipReader can't say where a part's bytes are, and it inflates a part in full
// whatever size it states, so this reads the zip's directory itself (APPNOTE.TXT 4.3) and
// inflates with zlib.
class Package
{
public:
    Package(const QString &path, const std::atomic_bool *cancel)
        : m_file(path)
        , m_cancel(cancel)
    {
        if (m_file.open(QIODevice::ReadOnly))
            readDirectory();
    }

    bool isReadable() const { return !m_entries.isEmpty(); }
    bool isCancelled() const { return m_cancel && m_cancel->load(); }
    QStringList parts() const { return m_entries.keys(); }

    // Returns the part's bytes, or empty when it's missing, damaged, encrypted, over
    // kMaxPartBytes, or the read was cancelled.
    QByteArray read(const QString &part)
    {
        const auto entry = m_entries.constFind(part);
        if (entry == m_entries.cend() || isCancelled())
            return {};
        const QByteArray local = readAt(entry->localHeader, 30);
        if (local.size() < 30 || u32(local.constData()) != 0x04034b50)
            return {};
        if (!m_file.seek(entry->localHeader + 30 + u16(local.constData() + 26) + u16(local.constData() + 28)))
            return {};
        if (entry->method == 0)
            return entry->compressed > kMaxPartBytes ? QByteArray() : m_file.read(entry->compressed);
        return inflate(entry->compressed);
    }

    // Returns the target of `part`'s relationship of type `type`, such as "slideLayout" or
    // "theme". Returns empty when there is none.
    QString related(const QString &part, const QString &type)
    {
        const qsizetype slash = part.lastIndexOf('/');
        if (slash < 0)
            return {};
        const QString folder = part.left(slash);
        QXmlStreamReader xml(read(folder + QStringLiteral("/_rels/") + part.mid(slash + 1) + QStringLiteral(".rels")));
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("Relationships") && xml.namespaceUri() == kRelationships)
                continue;   // descend into the list
            const QXmlStreamAttributes attributes = xml.attributes();
            if (attributes.value(QLatin1String("Type")).endsWith(QLatin1Char('/') + type)
                && attributes.value(QLatin1String("TargetMode")) != QLatin1String("External")) {
                const QString target = attributes.value(QLatin1String("Target")).toString();
                return target.startsWith('/') ? QDir::cleanPath(target.mid(1)) : QDir::cleanPath(folder + '/' + target);
            }
            xml.skipCurrentElement();
        }
        return {};
    }

private:
    struct Entry {
        quint16 method = 0;   // 0 stored, 8 deflated
        qint64 compressed = 0;
        qint64 localHeader = 0;
    };

    QByteArray readAt(qint64 offset, qint64 size)
    {
        return m_file.seek(offset) ? m_file.read(size) : QByteArray();
    }

    // Reads the central directory, which the end-of-central-directory record at the end of the
    // file points to. It skips entries this reader can't read: encrypted ones, ones compressed
    // other than by deflate, and Zip64 ones, which no slide's XML needs.
    void readDirectory()
    {
        const qint64 tailSize = qMin<qint64>(m_file.size(), 22 + 0xffff);   // the record and the longest comment
        const QByteArray tail = readAt(m_file.size() - tailSize, tailSize);
        const qsizetype end = tail.lastIndexOf(QByteArrayView("PK\x05\x06", 4));
        if (end < 0 || tail.size() - end < 22)
            return;
        const qint64 size = u32(tail.constData() + end + 12);
        const QByteArray directory = size <= kMaxPartBytes ? readAt(u32(tail.constData() + end + 16), size) : QByteArray();
        if (directory.size() != size)
            return;   // it doesn't fit in the file
        for (qsizetype at = 0; directory.size() - at >= 46 && u32(directory.constData() + at) == 0x02014b50;) {
            const char *header = directory.constData() + at;
            const qsizetype next = at + 46 + u16(header + 28) + u16(header + 30) + u16(header + 32);
            if (next > directory.size())
                break;
            const bool encrypted = u16(header + 8) & 1;
            const Entry entry{u16(header + 10), u32(header + 20), u32(header + 42)};
            const bool zip64 = entry.compressed == 0xffffffff || entry.localHeader == 0xffffffff;
            if (!encrypted && !zip64 && (entry.method == 0 || entry.method == 8))
                m_entries.insert(QString::fromUtf8(header + 46, u16(header + 28)), entry);
            at = next;
        }
    }

    // Inflates the deflate stream at the file's position, which is at most `compressed` bytes.
    // Stops once the result passes kMaxPartBytes, whatever size the zip states.
    QByteArray inflate(qint64 compressed)
    {
        z_stream stream{};
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)   // raw deflate, with no zlib header
            return {};
        const auto end = qScopeGuard([&] { inflateEnd(&stream); });
        QByteArray in;
        QByteArray chunk(kChunkBytes, Qt::Uninitialized);
        QByteArray out;
        for (int status = Z_OK; status != Z_STREAM_END;) {
            if (isCancelled())
                return {};
            if (stream.avail_in == 0) {
                in = m_file.read(qMin(compressed, kChunkBytes));
                if (in.isEmpty())
                    return {};   // the stream ends early
                compressed -= in.size();
                stream.next_in = reinterpret_cast<Bytef *>(in.data());
                stream.avail_in = uInt(in.size());
            }
            stream.next_out = reinterpret_cast<Bytef *>(chunk.data());
            stream.avail_out = uInt(chunk.size());
            status = ::inflate(&stream, Z_NO_FLUSH);
            if (status != Z_OK && status != Z_STREAM_END)
                return {};
            out.append(chunk.constData(), chunk.size() - stream.avail_out);
            if (out.size() > kMaxPartBytes)
                return {};
        }
        return out;
    }

    QFile m_file;
    const std::atomic_bool *m_cancel;
    QMap<QString, Entry> m_entries;
};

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
QStringList typefaces(const QByteArray &part)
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
QHash<QString, QString> themeFonts(const QByteArray &theme)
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

DeckFontsRead readDeckFonts(const QString &pptx, const std::atomic_bool *cancel)
{
    Package package(pptx, cancel);
    if (!package.isReadable())
        return {{}, QStringLiteral("The deck isn't a PowerPoint file Visualis can read.")};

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
    if (package.isCancelled())   // a part read after the cancel came back empty
        return {{}, QStringLiteral("Cancelled.")};
    return {fonts.values(), QString()};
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

FontCheck checkFonts(const QStringList &names, const QList<FontFace> &installed)
{
    FontCheck check;
    for (const QString &name : names) {
        const std::optional<FontFace> face = resolveFont(name, installed);
        if (!face)
            check.missing << name;
        else if (key(name) != key(face->family))
            check.rules << FontRule{name, *face};
    }
    return check;
}

} // namespace visualis
