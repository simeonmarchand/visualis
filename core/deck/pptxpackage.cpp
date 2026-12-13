#include "deck/pptxpackage.h"

#include <QDir>
#include <QHash>
#include <QXmlStreamReader>

namespace visualis {

namespace {
const QString kRelationships = QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships");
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
    return m_zip.read(part, kMaxPartBytes, m_cancel);
}

QList<PptxPackage::Relationship> PptxPackage::relationships(const QString &part)
{
    const qsizetype slash = part.lastIndexOf('/');
    if (slash < 0 && !part.isEmpty())
        return {};
    const QString folder = part.left(qMax(slash, 0));
    const QString rels = (folder.isEmpty() ? QString() : folder + '/') + QStringLiteral("_rels/") + part.mid(slash + 1)
                         + QStringLiteral(".rels");
    QList<Relationship> list;
    QXmlStreamReader xml(read(rels));
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("Relationships") && xml.namespaceUri() == kRelationships)
            continue;   // descend into the list
        const QXmlStreamAttributes attributes = xml.attributes();
        if (attributes.value(QLatin1String("TargetMode")) != QLatin1String("External")) {
            const QString target = attributes.value(QLatin1String("Target")).toString();
            list << Relationship{attributes.value(QLatin1String("Id")).toString(),
                                 attributes.value(QLatin1String("Type")).toString(),
                                 target.startsWith('/') ? QDir::cleanPath(target.mid(1))
                                                        : QDir::cleanPath(folder.isEmpty() ? target : folder + '/' + target)};
        }
        xml.skipCurrentElement();
    }
    return list;
}

QString PptxPackage::related(const QString &part, const QString &type)
{
    if (part.isEmpty())
        return {};
    for (const Relationship &r : relationships(part)) {
        if (r.type.endsWith(QLatin1Char('/') + type))
            return r.target;
    }
    return {};
}

QStringList PptxPackage::slides()
{
    QString presentation;
    for (const Relationship &r : relationships(QString())) {
        if (r.type.endsWith(QLatin1String("/officeDocument")))
            presentation = r.target;
    }
    if (presentation.isEmpty())
        return {};
    QHash<QString, QString> targets;
    for (const Relationship &r : relationships(presentation))
        targets.insert(r.id, r.target);

    QStringList slides;
    QXmlStreamReader xml(read(presentation));
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("sldId"))
            continue;
        // r:id, in the relationships namespace of Transitional or Strict Open XML.
        for (const QXmlStreamAttribute &a : xml.attributes()) {
            if (a.name() == QLatin1String("id") && a.namespaceUri().endsWith(QLatin1String("relationships"))) {
                if (const QString target = targets.value(a.value().toString()); !target.isEmpty())
                    slides << target;
            }
        }
    }
    return slides;
}

} // namespace visualis
