#include "deck/pptxpackage.h"

#include <QDir>
#include <QHash>
#include <QStringDecoder>
#include <QXmlStreamReader>

namespace visualis {

namespace {
const QString kRelationships = QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships");

// An XML part's text, decoded as QXmlStreamReader would detect it from the bytes. Empty when it
// isn't UTF-8 or UTF-16, the encodings Open Packaging Conventions allow, when it doesn't decode,
// or when it declares a DTD, which the conventions forbid: a DTD's entities could expand a small
// part into gigabytes of text. The readers parse this text, so they and the check read the same
// characters whatever the part's XML declaration says.
QString xmlText(const QByteArray &bytes)
{
    using Encoding = QStringConverter::Encoding;
    const Encoding encoding = QStringConverter::encodingForData(bytes, u'<').value_or(Encoding::Utf8);
    if (encoding != Encoding::Utf8 && encoding != Encoding::Utf16 && encoding != Encoding::Utf16LE
        && encoding != Encoding::Utf16BE)
        return {};
    QStringDecoder decoder(encoding);
    const QString text = decoder(bytes);
    if (decoder.hasError() || text.contains(QLatin1String("<!DOCTYPE")))
        return {};
    return text;
}

} // namespace

bool isOfficeRelationships(QStringView uri)
{
    return uri == QLatin1String("http://schemas.openxmlformats.org/officeDocument/2006/relationships")
           || uri == QLatin1String("http://purl.oclc.org/ooxml/officeDocument/relationships");
}

bool isPresentationMl(QStringView uri)
{
    return uri == QLatin1String("http://schemas.openxmlformats.org/presentationml/2006/main")
           || uri == QLatin1String("http://purl.oclc.org/ooxml/presentationml/main");
}

PptxPackage::PptxPackage(const QString &path, const std::atomic_bool *cancel, qint64 maxBytesRead)
    : m_zip(path)
    , m_cancel(cancel)
    , m_maxBytesRead(maxBytesRead)
{
}

QString PptxPackage::read(const QString &part)
{
    if (m_zip.bytesRead() >= m_maxBytesRead) {
        m_overBudget = true;
        return {};
    }
    return xmlText(m_zip.read(part, kMaxPartBytes, m_cancel));
}

QByteArray PptxPackage::readStart(const QString &part, qint64 maxBytes)
{
    if (m_zip.bytesRead() >= m_maxBytesRead)
        return {};
    return m_zip.readStart(part, maxBytes, m_cancel);
}

QString PptxPackage::error() const
{
    if (m_zip.names().isEmpty())
        return QStringLiteral("The deck isn't a PowerPoint file Visualis can read.");
    if (m_cancel && m_cancel->load())
        return QStringLiteral("Cancelled.");
    if (m_overBudget)
        return QStringLiteral("The deck is too large to read.");
    return {};
}

QList<PptxPackage::Relationship> PptxPackage::relationshipsIn(const QString &relsPart, const QString &folder)
{
    QList<Relationship> list;
    QXmlStreamReader xml(read(relsPart));
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("Relationships") && xml.namespaceUri() == kRelationships)
            continue;   // descend into the list
        const QXmlStreamAttributes attributes = xml.attributes();
        if (attributes.value(QLatin1String("TargetMode")) != QLatin1String("External")) {
            const QString target = attributes.value(QLatin1String("Target")).toString();
            list << Relationship{attributes.value(QLatin1String("Id")).toString(),
                                 attributes.value(QLatin1String("Type")).toString(),
                                 QDir::cleanPath(target.startsWith('/') ? target.mid(1) : folder + target)};
        }
        xml.skipCurrentElement();
    }
    return list;
}

QList<PptxPackage::Relationship> PptxPackage::relationshipsOf(const QString &part)
{
    const qsizetype slash = part.lastIndexOf('/');
    if (slash < 0)
        return {};
    const QString folder = part.left(slash + 1);
    return relationshipsIn(folder + QStringLiteral("_rels/") + part.mid(slash + 1) + QStringLiteral(".rels"), folder);
}

QString PptxPackage::related(const QString &part, const QString &type)
{
    for (const Relationship &r : relationshipsOf(part)) {
        if (r.type.endsWith(QLatin1Char('/') + type))
            return r.target;
    }
    return {};
}

QHash<QString, QString> PptxPackage::relationshipTargets(const QString &part)
{
    QHash<QString, QString> targets;
    for (const Relationship &r : relationshipsOf(part))
        targets.insert(r.id, r.target);
    return targets;
}

QString PptxPackage::presentation()
{
    for (const Relationship &r : relationshipsIn(QStringLiteral("_rels/.rels"), QString())) {
        if (r.type.endsWith(QLatin1String("/officeDocument")))
            return r.target;
    }
    return {};
}

QStringList PptxPackage::slides()
{
    const QString presentation = this->presentation();
    if (presentation.isEmpty())
        return {};
    const QHash<QString, QString> targets = relationshipTargets(presentation);

    QStringList slides;
    QXmlStreamReader xml(read(presentation));
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("sldId"))
            continue;
        for (const QXmlStreamAttribute &a : xml.attributes()) {
            if (a.name() == QLatin1String("id") && isOfficeRelationships(a.namespaceUri())) {   // r:id
                if (const QString target = targets.value(a.value().toString()); !target.isEmpty())
                    slides << target;
            }
        }
    }
    return slides;
}

} // namespace visualis
