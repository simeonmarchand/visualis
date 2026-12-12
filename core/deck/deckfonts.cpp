#include "deck/deckfonts.h"

#include <QDir>
#include <QHash>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QtCore/private/qzipreader_p.h>

namespace visualis {

namespace {

const QString kDrawingMl = QStringLiteral("http://schemas.openxmlformats.org/drawingml/2006/main");
const QString kRelationships = QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships");

// Bigger than any slide's XML. A deck's pictures and videos are parts too, but are never read.
constexpr qint64 kMaxPartBytes = 16 * 1024 * 1024;

class Package
{
public:
    explicit Package(const QString &path)
        : m_zip(path)
    {
        for (const QZipReader::FileInfo &info : m_zip.fileInfoList())
            m_sizes.insert(info.filePath, info.size);
    }

    bool isReadable() const { return m_zip.status() == QZipReader::NoError && !m_sizes.isEmpty(); }
    QStringList parts() const { return m_sizes.keys(); }

    QByteArray read(const QString &part) const
    {
        const auto size = m_sizes.constFind(part);
        if (size == m_sizes.cend() || *size > kMaxPartBytes)
            return {};
        return m_zip.fileData(part);
    }

    // The part that `part`'s relationship of `type` points at ("slideLayout", "theme"), or empty.
    QString related(const QString &part, const QString &type) const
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
    QZipReader m_zip;
    QMap<QString, qint64> m_sizes;
};

// The typefaces a slide, layout or master names, in `<a:latin|ea|cs typeface=…>`.
QStringList typefaces(const QByteArray &part)
{
    QStringList faces;
    QXmlStreamReader xml(part);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.namespaceUri() != kDrawingMl)
            continue;
        const QStringView name = xml.name();
        if (name == QLatin1String("latin") || name == QLatin1String("ea") || name == QLatin1String("cs"))
            faces << xml.attributes().value(QLatin1String("typeface")).trimmed().toString();
    }
    return faces;
}

// A theme's major (heading) and minor (body) fonts, by the names that refer to them: "+mj-lt"
// is the major Latin font, "+mn-ea" the minor East Asian one. Per-script fallbacks
// (`<a:font script=…>`) are left out: PowerPoint uses them only for text in that script.
QHash<QString, QString> themeFonts(const QByteArray &theme)
{
    QHash<QString, QString> fonts;
    QXmlStreamReader xml(theme);
    QString prefix;
    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        if (xml.namespaceUri() != kDrawingMl)
            continue;
        const QStringView name = xml.name();
        if (name == QLatin1String("majorFont") || name == QLatin1String("minorFont")) {
            prefix = token == QXmlStreamReader::StartElement
                         ? (name == QLatin1String("majorFont") ? QStringLiteral("+mj-") : QStringLiteral("+mn-"))
                         : QString();
        } else if (token == QXmlStreamReader::StartElement && !prefix.isEmpty()
                   && (name == QLatin1String("latin") || name == QLatin1String("ea") || name == QLatin1String("cs"))) {
            fonts.insert(prefix + (name == QLatin1String("latin") ? QStringLiteral("lt") : name.toString()), xml.attributes().value(QLatin1String("typeface")).trimmed().toString());
        }
    }
    return fonts;
}

} // namespace

DeckFontsRead readDeckFonts(const QString &pptx)
{
    const Package package(pptx);
    if (!package.isReadable())
        return {{}, QStringLiteral("The deck isn't a PowerPoint file Visualis can read.")};

    // Each slide, layout and master, with the theme its "+mj-lt" and the like refer to.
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
    return {fonts.values(), QString()};
}

} // namespace visualis
