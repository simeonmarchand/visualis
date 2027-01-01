#include "scripture/passagequery.h"

#include <algorithm>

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
    emit changed();
}

void PassageQuery::endClick()
{
    m_clicked.clear();
    m_clickIsFor.reset();
    m_used = false;
}

void PassageQuery::pick(const QString &abbrev)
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
    pick(m_choices[(picked - m_choices.cbegin() + 1) % m_choices.size()].abbrev);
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
