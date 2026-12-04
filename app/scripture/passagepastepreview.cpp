#include "passagepastepreview.h"

#include <QSet>

using namespace visualis;

PassagePastePreview::PassagePastePreview(QObject *parent)
    : QObject(parent)
{
    parse();
}

void PassagePastePreview::setReference(const QString &reference)
{
    if (reference == m_reference)
        return;
    m_reference = reference;
    parse();
}

void PassagePastePreview::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    parse();
}

void PassagePastePreview::parse()
{
    // A blank reference goes to the parser, which says there's nothing to match against.
    const bool blank = m_reference.trimmed().isEmpty();
    const ParsedReference reference = parseReference(m_reference);
    m_parsed = {};
    if (!blank && !reference.ok())
        m_parsed.mismatches << QStringLiteral("The reference can't be read: %1.").arg(reference.error);
    else if (blank || !m_text.trimmed().isEmpty())
        m_parsed = parsePastedPassage(m_text, reference.ranges);
    emit changed();
}

QVariantList PassagePastePreview::verses() const
{
    QSet<std::pair<QString, int>> chapters;
    for (const Verse &v : m_parsed.passage.verses)
        chapters.insert({v.book, v.chapter});
    QVariantList out;
    for (const Verse &v : m_parsed.passage.verses) {
        const QString label = chapters.size() > 1 ? QStringLiteral("%1:%2").arg(v.chapter).arg(v.verse)
                                                  : QString::number(v.verse);
        out << QVariantMap{{"label", label}, {"text", v.text}, {"missing", v.missing}, {"paragraph", v.paragraph}};
    }
    return out;
}

QVariantMap PassagePastePreview::passage() const
{
    QVariantList verses;
    for (const Verse &v : m_parsed.passage.verses)
        verses << QVariantMap{{"book", v.book},         {"chapter", v.chapter},     {"verse", v.verse},
                              {"text", v.text},         {"markup", v.markup},       {"paragraph", v.paragraph},
                              {"missing", v.missing}};
    return {{"reference", formatReference(m_parsed.passage.ranges)}, {"text", m_text}, {"verses", verses}};
}
