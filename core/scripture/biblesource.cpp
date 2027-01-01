#include "scripture/biblesource.h"

#include <utility>

namespace visualis {

namespace {

// Far more than the readings of a service have. Past it, those looked up longest ago go.
constexpr int kMaxVersesKept = 20'000;

QString readKey(const QString &abbrev, const QList<VerseRange> &ranges)
{
    QString key = abbrev.toCaseFolded();
    for (const VerseRange &r : ranges)
        key += QStringLiteral("|%1 %2:%3-%4:%5").arg(r.book).arg(r.startChapter).arg(r.startVerse.value_or(-1))
                   .arg(r.endChapter).arg(r.endVerse.value_or(-1));
    return key;
}

} // namespace

QString missingText(const QString &what, TextState state)
{
    switch (state) {
    case TextState::Here:
        break;
    case TextState::NotInBuild:
        return QStringLiteral("%1 isn't in this build.").arg(what);
    case TextState::NotOnMac:
        return QStringLiteral("%1 isn't installed on this Mac.").arg(what);
    case TextState::Damaged:
        return QStringLiteral("The text of %1 is damaged.").arg(what);
    case TextState::TooNew:
        return QStringLiteral("A newer Visualis installed %1.").arg(what);
    case TextState::Unreadable:
        return QStringLiteral("The text of %1 can't be read right now.").arg(what);
    case TextState::NotFetched:
        return QStringLiteral("%1 hasn't been fetched from API.Bible yet.").arg(what);
    case TextState::Expired:
        return QStringLiteral("%1 is over %2 days old, so it has to be fetched again.").arg(what).arg(kTextExpiredDays);
    }
    return {};
}

BibleSource::BibleSource(const BibleTexts &texts)
    : m_texts(texts)
    , m_bundled(std::make_unique<BundledSource>(texts.bundledPath))
    , m_read(kMaxVersesKept)
{
}

void BibleSource::setTexts(const BibleTexts &texts)
{
    if (texts.bundledPath != m_texts.bundledPath)
        m_bundled = std::make_unique<BundledSource>(texts.bundledPath);
    if (texts.installedPath != m_texts.installedPath)
        m_read.clear();   // another library's
    m_installed.reset();   // the file may have been replaced
    const BibleTexts before = std::exchange(m_texts, texts);
    for (const QString &key : m_read.keys()) {
        const QString abbrev = key.section(QLatin1Char('|'), 0, 0);
        const InstalledText *was = findInstalled(before, abbrev);
        const InstalledText *now = findInstalled(m_texts, abbrev);
        const bool same = was && now && was->changes == now->changes
            && (now->state == TextState::Here || now->state == TextState::Unreadable);
        if (!same)
            m_read.remove(key);
    }
}

const InstalledText *BibleSource::findInstalled(const BibleTexts &texts, const QString &translation)
{
    for (const InstalledText &t : texts.installed)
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
    if (saysDamaged(error)) {
        m_read.clear();
        return TextState::Damaged;
    }
    if (saysLocked(error))
        m_unreadable = true;   // trying again wouldn't help with anything else, such as a bad sector
    return TextState::Unreadable;
}

bool BibleSource::takeUnreadable()
{
    return std::exchange(m_unreadable, false);
}

const ApiText *BibleSource::findApi(const QString &translation) const
{
    for (const ApiText &t : m_texts.api)
        if (t.abbrev.compare(translation, Qt::CaseInsensitive) == 0)
            return &t;
    return nullptr;
}

PassageResult BibleSource::verses(const QString &translation, const QList<VerseRange> &ranges)
{
    if (const ApiText *api = findApi(translation))
        return fetchedVerses(m_texts.fetched ? *m_texts.fetched : FetchedChapters(), *api, ranges, QDateTime::currentDateTimeUtc());
    const InstalledText *text = findInstalled(m_texts, translation);
    if (!text)
        return m_bundled->verses(translation, ranges);
    const QString key = readKey(text->abbrev, ranges);
    TextState state = text->state;
    if (state == TextState::Here) {
        if (BundledSource *source = installed()) {
            PassageResult found = source->verses(text->abbrev, ranges);
            state = stateAfterLookup();
            if (state == TextState::Here) {
                m_read.insert(key, new PassageResult(found), int(qMax<qsizetype>(1, found.passage.verses.size())));
                return found;
            }
        } else {
            state = TextState::Unreadable;
        }
    }
    if (const PassageResult *before = m_read.object(key); before && state == TextState::Unreadable)
        return *before;
    return {{translation, ranges, {}}, missingText(text->abbrev, state)};
}

VerseMatches BibleSource::findVerses(const QString &translation, const QString &text, int limit)
{
    if (findApi(translation))   // only the chapters that readings name are here, so a search would mislead
        return {};
    const InstalledText *found = findInstalled(m_texts, translation);
    if (!found)
        return m_bundled->findVerses(translation, text, limit);
    BundledSource *source = found->state == TextState::Here ? installed() : nullptr;
    if (!source)
        return {};
    const VerseMatches matches = source->findVerses(found->abbrev, text, limit);
    stateAfterLookup();
    return matches;
}

} // namespace visualis
