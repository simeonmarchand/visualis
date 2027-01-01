#include "scripture/passagequery.h"

#include "scripture/apibibles.h"
#include "scripture/books.h"

#include <algorithm>

using namespace visualis;

namespace {

constexpr int kMaxChapters = 10;

// Whether to fetch `ranges` while the operator is typing. A whole book, or a long part of one, is probably an
// unfinished reference. Adding the passage to a service always fetches it.
bool worthAsking(const QList<VerseRange> &ranges)
{
    const bool wholeBook = std::any_of(ranges.cbegin(), ranges.cend(), [](const VerseRange &r) {
        const ScriptureBook *book = scriptureBookByCode(r.book);
        return book && book->chapters > 1 && r.startChapter == 1 && r.endChapter == book->chapters && !r.startVerse && !r.endVerse;
    });
    return !wholeBook && chaptersIn(ranges).size() <= kMaxChapters;
}

} // namespace

PassageQuery::PassageQuery(QObject *parent)
    : QObject(parent)
{
    m_ask.setSingleShot(true);
    m_ask.callOnTimeout(this, &PassageQuery::ask);
    m_slow.setSingleShot(true);
    m_slow.callOnTimeout(this, [this] {
        m_isSlow = true;
        update();
    });
    setWaits(kPauseMs, kSlowMs);
    biblesChanged();
}

ApiBibles *PassageQuery::fetcher() const
{
    return m_fetcher;
}

void PassageQuery::setFetcher(ApiBibles *fetcher)
{
    if (fetcher == m_fetcher)
        return;
    if (m_fetcher)
        disconnect(m_fetcher, nullptr, this, nullptr);
    m_fetcher = fetcher;
    if (fetcher)
        connect(fetcher, &ApiBibles::changed, this, &PassageQuery::update);
    update();
}

void PassageQuery::setBibles(BibleLibrary *bibles)
{
    if (bibles == m_bibles)
        return;
    if (m_bibles)
        disconnect(m_bibles, nullptr, this, nullptr);
    m_bibles = bibles;
    if (bibles)
        connect(bibles, &BibleLibrary::changed, this, &PassageQuery::biblesChanged);
    biblesChanged();
}

void PassageQuery::biblesChanged()
{
    m_default = BibleLibrary::defaultOf(m_bibles);
    QList<Choice> choices{{m_default, m_default}};
    const QVariantList registered = m_bibles ? m_bibles->translations() : QVariantList();
    for (const QVariant &entry : registered) {
        const QVariantMap t = entry.toMap();
        const Choice choice{t.value("abbrev").toString(), t.value("name").toString()};
        if (choice.abbrev.compare(m_default, Qt::CaseInsensitive) == 0)
            choices.first() = choice;   // listed even when its text isn't here: it's what the church uses
        else if (t.value("ready").toBool())
            choices << choice;
    }
    m_default = choices.first().abbrev;
    if (choices != m_choices) {
        m_choices = choices;
        emit translationsChanged();
    }
    read();
}

QVariantList PassageQuery::translations() const
{
    QVariantList out;
    for (const Choice &c : m_choices)
        out << QVariantMap{{"abbrev", c.abbrev}, {"name", c.name}};
    return out;
}

bool PassageQuery::offers(const QString &abbrev) const
{
    return std::any_of(m_choices.cbegin(), m_choices.cend(), [&](const Choice &c) { return c.abbrev == abbrev; });
}

QString PassageQuery::translation() const
{
    const QString &later = m_clickIsLater ? m_clicked : m_typed;
    const QString &earlier = m_clickIsLater ? m_typed : m_clicked;
    return !later.isEmpty() ? later : !earlier.isEmpty() ? earlier : m_default;
}

void PassageQuery::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    read();
}

void PassageQuery::read()
{
    QStringList abbreviations;
    for (const Choice &c : std::as_const(m_choices))
        abbreviations << c.abbrev;
    TranslatedReference found = readReference(m_text, abbreviations);
    m_read = std::move(found.read);
    if (m_read.written.isEmpty()) {
        m_typed.clear();
        endClick();
    } else if (m_read.ok()) {
        if (m_clickIsFor && *m_clickIsFor != m_read.ranges)
            endClick();
        // A text that can't be read keeps m_typed. Otherwise, correcting the verse before "BSB" would make BSB count
        // as later than a click.
        if (found.translation != m_typed) {
            m_typed = found.translation;
            m_clickIsLater = m_typed.isEmpty();
        }
    }
    update();
}

void PassageQuery::update()
{
    // A translation that was turned off is no longer picked.
    if (!offers(m_clicked))
        m_clicked.clear();
    if (!offers(m_typed))
        m_typed.clear();
    m_problem = m_read.ok() && m_bibles ? m_bibles->whyNotShown(translation(), m_read.ranges) : QString();
    followText();
    emit changed();
}

void PassageQuery::followText()
{
    const QString now = translation();
    const bool another = now != m_followed || m_read.ranges != m_followedRanges;
    m_followed = now;
    m_followedRanges = m_read.ranges;
    using Outlook = ApiBibles::Outlook;
    const Outlook outlook = m_fetcher && m_read.ok() ? m_fetcher->outlook(now, m_read.ranges) : Outlook{};
    const bool canAsk = worthAsking(m_read.ranges);

    m_getting = outlook.kind == Outlook::OnTheWay || (outlook.kind == Outlook::NotAsked && canAsk);
    if (m_getting)
        m_problem.clear();
    else if (!outlook.why.isEmpty())
        m_problem = outlook.why;

    if (another || outlook.kind == Outlook::NotMissing)
        m_ask.stop();
    // After an error, this requests only a different passage. ApiBibles retries the failed one by itself.
    if (canAsk && !m_ask.isActive() && (outlook.kind == Outlook::NotAsked || (another && outlook.kind == Outlook::Later)))
        m_ask.start();

    if (another || !m_getting) {
        m_slow.stop();
        m_isSlow = false;
    }
    if (m_getting && !m_isSlow && !m_slow.isActive())
        m_slow.start();
    // Once offered, it stays while ApiBibles retries, so that it isn't gone as the operator clicks it.
    const bool stillOffered = !another && m_getting && !m_instead.isEmpty();
    m_instead = m_isSlow || stillOffered || !outlook.why.isEmpty() ? findInstead() : QString();
}

QString PassageQuery::findInstead() const
{
    for (const QString &abbrev : {m_default, m_bibles ? m_bibles->fallbackTranslation() : QString()})
        if (abbrev != translation() && offers(abbrev) && m_bibles && m_bibles->whyNotShown(abbrev, m_read.ranges).isEmpty())
            return abbrev;
    return {};
}

void PassageQuery::ask()
{
    m_ask.stop();
    if (m_fetcher && m_read.ok() && worthAsking(m_read.ranges))
        m_fetcher->want(translation(), m_read.ranges);
}

QString PassageQuery::progress() const
{
    if (!m_getting)
        return {};
    const QString getting = tr("Getting %1 (%2)…").arg(reference(), translation());
    return m_isSlow ? tr("API.Bible hasn't answered yet.") + u' ' + getting : getting;
}

void PassageQuery::endClick()
{
    m_clicked.clear();
    m_clickIsFor.reset();
    m_used = false;
}

void PassageQuery::pick(const QString &abbrev)
{
    choose(abbrev);
    if (m_ask.isActive())
        ask();   // a click isn't followed by more typing
}

void PassageQuery::choose(const QString &abbrev)
{
    if (!offers(abbrev))
        return;
    m_clicked = abbrev;
    m_clickIsLater = true;
    update();
}

void PassageQuery::pickNext()
{
    const QString now = translation();
    const auto picked = std::find_if(m_choices.cbegin(), m_choices.cend(), [&](const Choice &c) { return c.abbrev == now; });
    choose(m_choices[(picked - m_choices.cbegin() + 1) % m_choices.size()].abbrev);
}

void PassageQuery::setUsed(bool used)
{
    m_used = used;
    if (used)
        m_clickIsFor = m_read.ranges;
}

void PassageQuery::startOver()
{
    endClick();
    update();
}

void PassageQuery::closed()
{
    if (m_used)
        startOver();
    else if (!m_clicked.isEmpty())
        m_clickIsFor = m_read.ranges;
}
