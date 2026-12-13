#include "deck/pptxpackage.h"

#include <QDir>
#include <QHash>
#include <QXmlStreamReader>

namespace visualis {

namespace {
const QString kRelationships = QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships");

// The namespace of r:id and other references to relationships, and its name in decks saved as
// "Strict Open XML".
bool isOfficeRelationships(QStringView uri)
{
    return uri == QLatin1String("http://schemas.openxmlformats.org/officeDocument/2006/relationships")
           || uri == QLatin1String("http://purl.oclc.org/ooxml/officeDocument/relationships");
}
// Whether an XML part declares a DTD, in UTF-8 or UTF-16, the encodings Open Packaging Conventions
// allow. Markup is the only place "<!DOCTYPE" can appear unescaped.
bool declaresDtd(const QByteArray &part)
{
    static const QByteArray utf8("<!DOCTYPE");
    static const QByteArray utf16le = [] {
        QByteArray b;
        for (const char c : utf8)
            b += QByteArray(1, c) + QByteArray(1, '\0');
        return b;
    }();
    static const QByteArray utf16be = QByteArray(1, '\0') + utf16le.chopped(1);
    return part.contains(utf8) || part.contains(utf16le) || part.contains(utf16be);
}

} // namespace

PptxPackage::PptxPackage(const QString &path, const std::atomic_bool *cancel, qint64 maxBytesRead)
    : m_zip(path)
    , m_cancel(cancel)
    , m_maxBytesRead(maxBytesRead)
{
}

QByteArray PptxPackage::read(const QString &part)
{
    if (m_zip.bytesRead() >= m_maxBytesRead) {
        m_overBudget = true;
        return {};
    }
    const QByteArray bytes = m_zip.read(part, kMaxPartBytes, m_cancel);
    return declaresDtd(bytes) ? QByteArray() : bytes;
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

QStringList PptxPackage::slides()
{
    QString presentation;
    for (const Relationship &r : relationshipsIn(QStringLiteral("_rels/.rels"), QString())) {
        if (r.type.endsWith(QLatin1String("/officeDocument")))
            presentation = r.target;
    }
    if (presentation.isEmpty())
        return {};
    QHash<QString, QString> targets;
    for (const Relationship &r : relationshipsOf(presentation))
        targets.insert(r.id, r.target);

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
