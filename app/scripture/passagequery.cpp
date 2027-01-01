#include "scripture/passagequery.h"

#include "scripture/translationstore.h"

using namespace visualis;

PassageQuery::PassageQuery(QObject *parent)
    : QObject(parent)
{
    biblesChanged();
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
    const QString byDefault = m_bibles ? m_bibles->defaultTranslation()
                                       : QString::fromLatin1(TranslationStore::kDefaultTranslation);
    QVariantList translations{QVariantMap{{"abbrev", byDefault}, {"name", byDefault}}};
    const QVariantList registered = m_bibles ? m_bibles->translations() : QVariantList();
    for (const QVariant &entry : registered) {
        const QVariantMap t = entry.toMap();
        const QVariantMap listed{{"abbrev", t.value("abbrev")}, {"name", t.value("name")}};
        if (t.value("abbrev").toString().compare(byDefault, Qt::CaseInsensitive) == 0)
            translations.first() = listed;   // listed even when its text isn't here: it's what the church uses
        else if (t.value("ready").toBool())
            translations << listed;
    }
    if (translations != m_translations) {
        m_translations = translations;
        emit translationsChanged();
    }
    read();
}

QStringList PassageQuery::abbreviations() const
{
    QStringList out;
    for (const QVariant &t : m_translations)
        out << t.toMap().value("abbrev").toString();
    return out;
}

QString PassageQuery::translation() const
{
    return m_pick.isEmpty() ? abbreviations().first() : m_pick;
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
    TranslatedReference found = readReference(m_text, abbreviations());
    m_read = std::move(found.read);
    if (m_read.written.isEmpty()) {
        m_typed.clear();
        m_pick.clear();
    } else if (m_read.ok() && found.translation != m_typed) {
        // A text that can't be read keeps m_typed, so correcting the verse before "BSB" doesn't pick BSB again
        // over a later click.
        m_typed = found.translation;
        if (!m_typed.isEmpty())
            m_pick = m_typed;
    }
    setPick(m_pick);
}

void PassageQuery::setPick(const QString &abbrev)
{
    m_pick = abbreviations().contains(abbrev) ? abbrev : QString();   // one that was turned off isn't picked any more
    m_problem = m_read.ok() && m_bibles ? m_bibles->whyNotShown(translation(), m_read.ranges) : QString();
    emit changed();
}

void PassageQuery::pick(const QString &abbrev)
{
    if (abbreviations().contains(abbrev))
        setPick(abbrev);
}

void PassageQuery::pickNext()
{
    const QStringList all = abbreviations();
    setPick(all[(all.indexOf(translation()) + 1) % all.size()]);
}

void PassageQuery::startOver()
{
    setPick(m_typed);
}
