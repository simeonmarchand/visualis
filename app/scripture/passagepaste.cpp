#include "passagepaste.h"

#include <QSet>

using namespace visualis;

PassagePaste::PassagePaste(QObject *parent)
    : QObject(parent)
{
    parse();
}

void PassagePaste::setReference(const QString &reference)
{
    if (reference == m_reference)
        return;
    m_reference = reference;
    parse();
}

void PassagePaste::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    parse();
}

void PassagePaste::parse()
{
    const ParsedReference reference = parseReference(m_reference);
    if (reference.ok()) {
        m_parsed = parsePastedPassage(m_text, reference.ranges);
    } else {
        m_parsed = {};
        m_parsed.mismatches << (m_reference.trimmed().isEmpty()
                                    ? QStringLiteral("The reading has no reference to match the verses against.")
                                    : QStringLiteral("The reference can't be read: %1.").arg(reference.error));
    }
    emit changed();
}

QVariantList PassagePaste::verses() const
{
    QSet<QString> chapters;
    for (const Verse &v : m_parsed.passage.verses)
        chapters.insert(v.book + QString::number(v.chapter));
    QVariantList out;
    for (const Verse &v : m_parsed.passage.verses) {
        const QString label = chapters.size() > 1 ? QStringLiteral("%1:%2").arg(v.chapter).arg(v.verse)
                                                  : QString::number(v.verse);
        out << QVariantMap{{"label", label}, {"text", v.text}, {"missing", v.missing}, {"paragraph", v.paragraph}};
    }
    return out;
}

QVariantMap PassagePaste::passage() const
{
    QVariantList verses;
    for (const Verse &v : m_parsed.passage.verses)
        verses << QVariantMap{{"book", v.book},         {"chapter", v.chapter},     {"verse", v.verse},
                              {"text", v.text},         {"markup", v.markup},       {"paragraph", v.paragraph},
                              {"missing", v.missing}};
    return {{"reference", formatReference(m_parsed.passage.ranges)}, {"text", m_text}, {"verses", verses}};
}
