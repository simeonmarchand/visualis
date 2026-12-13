#pragma once

#include "deck/zipreader.h"

#include <QBuffer>
#include <QByteArray>
#include <QFile>
#include <QMap>
#include <QString>
#include <QtCore/private/qzipwriter_p.h>
#include <QtEndian>

// Builds small .pptx files for tests (#484). Each file has only the parts its test names, so
// each test shows which parts the reader follows. The files never contain church content.
// Hidden from moc, because moc misparses the namespace when it reaches the raw strings below.
#ifndef Q_MOC_RUN
namespace syntheticdeck {

constexpr char kA[] = "http://schemas.openxmlformats.org/drawingml/2006/main";

// Builds a slide, layout or master part whose text runs use `fonts`. Each font goes in
// `<a:latin typeface=…>` by default, or in the element named before a colon, as in
// "ea:MS Gothic" or "cs:Arial".
inline QByteArray part(const char *root, const QStringList &fonts)
{
    QString runs;
    for (const QString &font : fonts) {
        const qsizetype colon = font.indexOf(':');
        const QString element = colon > 0 && colon <= 3 ? font.left(colon) : QStringLiteral("latin");
        const QString face = colon > 0 && colon <= 3 ? font.mid(colon + 1) : font;
        runs += QStringLiteral("<a:r><a:rPr><a:%1 typeface=\"%2\"/></a:rPr><a:t>x</a:t></a:r>").arg(element, face.toHtmlEscaped());
    }
    return QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<p:%1 xmlns:a="%2" xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main"><p:cSld><p:spTree><p:sp><p:txBody><a:p>%3</a:p></p:txBody></p:sp></p:spTree></p:cSld></p:%1>
)")
        .arg(QLatin1String(root), QLatin1String(kA), runs)
        .toUtf8();
}

inline QByteArray slide(const QStringList &fonts) { return part("sld", fonts); }
inline QByteArray layout(const QStringList &fonts) { return part("sldLayout", fonts); }
inline QByteArray master(const QStringList &fonts) { return part("sldMaster", fonts); }

inline QByteArray theme(const QString &major, const QString &minor)
{
    return QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<a:theme xmlns:a="%1" name="Office"><a:themeElements><a:fontScheme name="Office">
<a:majorFont><a:latin typeface="%2"/><a:ea typeface=""/><a:cs typeface=""/><a:font script="Jpan" typeface="Yu Gothic Light"/></a:majorFont>
<a:minorFont><a:latin typeface="%3"/><a:ea typeface=""/><a:cs typeface=""/><a:font script="Jpan" typeface="Yu Gothic"/></a:minorFont>
</a:fontScheme></a:themeElements></a:theme>
)")
        .arg(QLatin1String(kA), major.toHtmlEscaped(), minor.toHtmlEscaped())
        .toUtf8();
}

// Builds a part's relationships from each target and the last word of its type, such as
// "slideLayout", "slideMaster" or "theme".
inline QByteArray rels(const QList<QPair<QString, QString>> &typeAndTarget)
{
    QString list;
    int id = 1;
    for (const auto &[type, target] : typeAndTarget)
        list += QStringLiteral(R"(<Relationship Id="rId%1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/%2" Target="%3"/>)")
                    .arg(id++)
                    .arg(type, target);
    return QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">%1</Relationships>
)")
        .arg(list)
        .toUtf8();
}

// Deflates each part, or stores it uncompressed when `compress` is false.
inline bool write(const QString &path, const QMap<QString, QByteArray> &parts, bool compress = true)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QZipWriter zip(&file);
    zip.setCompressionPolicy(compress ? QZipWriter::AlwaysCompress : QZipWriter::NeverCompress);
    for (auto it = parts.cbegin(); it != parts.cend(); ++it)
        zip.addFile(it.key(), it.value());
    zip.close();
    return zip.status() == QZipWriter::NoError;
}

// Returns the offset in `zip` where `part`'s local header starts, or where its central directory
// entry starts when `local` is false. Returns -1 when there is none. Tests use it to damage a zip.
inline qsizetype headerOf(const QByteArray &zip, const QByteArray &part, bool local)
{
    namespace zf = visualis::zipformat;
    char signature[4];
    qToLittleEndian(local ? zf::local::kSignature : zf::central::kSignature, signature);
    const int nameLengthAt = local ? zf::local::kNameLength : zf::central::kNameLength;
    const int nameAt = local ? zf::local::kSize : zf::central::kSize;
    for (qsizetype at = zip.indexOf(QByteArrayView(signature, 4)); at >= 0; at = zip.indexOf(QByteArrayView(signature, 4), at + 1)) {
        if (at + nameAt > zip.size())
            continue;
        if (zip.mid(at + nameAt, qFromLittleEndian<quint16>(zip.constData() + at + nameLengthAt)) == part)
            return at;
    }
    return -1;
}

// One slide on one layout on one master with one theme, the usual structure of a deck.
inline QMap<QString, QByteArray> oneSlide(const QStringList &slideFonts, const QStringList &layoutFonts = {},
                                          const QStringList &masterFonts = {},
                                          const QString &major = QStringLiteral("Major Theme Font"),
                                          const QString &minor = QStringLiteral("Minor Theme Font"))
{
    return {
        {"ppt/slides/slide1.xml", slide(slideFonts)},
        {"ppt/slides/_rels/slide1.xml.rels", rels({{"slideLayout", "../slideLayouts/slideLayout1.xml"}})},
        {"ppt/slideLayouts/slideLayout1.xml", layout(layoutFonts)},
        {"ppt/slideLayouts/_rels/slideLayout1.xml.rels", rels({{"slideMaster", "../slideMasters/slideMaster1.xml"}})},
        {"ppt/slideMasters/slideMaster1.xml", master(masterFonts)},
        {"ppt/slideMasters/_rels/slideMaster1.xml.rels",
         rels({{"slideLayout", "../slideLayouts/slideLayout1.xml"}, {"theme", "../theme/theme1.xml"}})},
        {"ppt/theme/theme1.xml", theme(major, minor)},
    };
}

} // namespace syntheticdeck
#endif
