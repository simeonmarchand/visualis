#include "scripture/biblesource.h"

namespace visualis {

BibleSource::BibleSource(const BibleTexts &texts)
    : m_texts(texts)
    , m_bundled(texts.bundledPath)
{
}

QString BibleSource::installedName(const QString &translation) const
{
    for (const QString &abbrev : m_texts.installed)
        if (abbrev.compare(translation, Qt::CaseInsensitive) == 0)
            return abbrev;
    return {};
}

BundledSource *BibleSource::installedWith(const QString &abbrev)
{
    if (!m_installed) {
        m_installed = std::make_unique<BundledSource>(m_texts.installedPath);
        for (const BundledTranslation &t : m_installed->translations())   // none when it can't be opened
            m_present << t.abbrev;
    }
    return m_present.contains(abbrev) ? m_installed.get() : nullptr;
}

PassageResult BibleSource::verses(const QString &translation, const QList<VerseRange> &ranges)
{
    const QString installed = installedName(translation);
    if (installed.isEmpty())
        return m_bundled.verses(translation, ranges);
    if (BundledSource *source = installedWith(installed))
        return source->verses(installed, ranges);
    return {{translation, ranges, {}}, QStringLiteral("%1 isn't installed on this Mac.").arg(installed)};
}

VerseMatches BibleSource::findVerses(const QString &translation, const QString &text, int limit)
{
    const QString installed = installedName(translation);
    if (installed.isEmpty())
        return m_bundled.findVerses(translation, text, limit);
    BundledSource *source = installedWith(installed);
    return source ? source->findVerses(installed, text, limit) : VerseMatches();
}

} // namespace visualis
