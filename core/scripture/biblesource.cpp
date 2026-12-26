#include "scripture/biblesource.h"

#include <utility>

namespace visualis {

QString missingText(const QString &abbrev, TextState state)
{
    switch (state) {
    case TextState::Here:
        break;
    case TextState::NotInBuild:
        return QStringLiteral("%1 isn't in this build.").arg(abbrev);
    case TextState::NotOnMac:
        return QStringLiteral("%1 isn't installed on this Mac.").arg(abbrev);
    case TextState::Damaged:
        return QStringLiteral("The text of %1 is damaged.").arg(abbrev);
    case TextState::TooNew:
        return QStringLiteral("A newer Visualis installed %1.").arg(abbrev);
    case TextState::Unreadable:
        return QStringLiteral("The text of %1 can't be read right now.").arg(abbrev);
    }
    return {};
}

BibleSource::BibleSource(const BibleTexts &texts)
    : m_texts(texts)
    , m_bundled(texts.bundledPath)
{
}

const InstalledText *BibleSource::findInstalled(const QString &translation) const
{
    for (const InstalledText &t : m_texts.installed)
        if (t.abbrev.compare(translation, Qt::CaseInsensitive) == 0)
            return &t;
    return nullptr;
}

BundledSource *BibleSource::installed()
{
    if (!m_installed)
        m_installed = std::make_unique<BundledSource>(m_texts.installedPath);
    if (!m_installed->openError().isEmpty()) {
        m_unreadable = true;
        m_installed.reset();   // the next lookup tries again
    }
    return m_installed.get();
}

TextState BibleSource::stateAfterLookup()
{
    const QSqlError error = m_installed->lastError();
    if (!error.isValid())
        return TextState::Here;
    if (saysDamaged(error))
        return TextState::Damaged;
    m_unreadable = true;
    return TextState::Unreadable;
}

bool BibleSource::takeUnreadable()
{
    return std::exchange(m_unreadable, false);
}

PassageResult BibleSource::verses(const QString &translation, const QList<VerseRange> &ranges)
{
    const InstalledText *text = findInstalled(translation);
    if (!text)
        return m_bundled.verses(translation, ranges);
    TextState state = text->state;
    if (state == TextState::Here) {
        if (BundledSource *source = installed()) {
            PassageResult found = source->verses(text->abbrev, ranges);
            state = stateAfterLookup();
            if (state == TextState::Here)
                return found;
        } else {
            state = TextState::Unreadable;
        }
    }
    return {{translation, ranges, {}}, missingText(text->abbrev, state)};
}

VerseMatches BibleSource::findVerses(const QString &translation, const QString &text, int limit)
{
    const InstalledText *found = findInstalled(translation);
    if (!found)
        return m_bundled.findVerses(translation, text, limit);
    BundledSource *source = found->state == TextState::Here ? installed() : nullptr;
    if (!source)
        return {};
    const VerseMatches matches = source->findVerses(found->abbrev, text, limit);
    stateAfterLookup();
    return matches;
}

} // namespace visualis
