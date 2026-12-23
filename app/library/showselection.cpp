#include "showselection.h"

ShowSelection::Listed ShowSelection::read(const QVariantList &maps)
{
    Listed listed;
    QSet<Slide> seen;
    for (const QVariant &v : maps) {
        const QVariantMap map = v.toMap();
        const Slide slide{map.value(QStringLiteral("songId")).toString(), map.value(QStringLiteral("slideKey")).toString()};
        if (slide.second.isEmpty()) {
            ++listed.skipped;
        } else if (!seen.contains(slide)) {
            seen.insert(slide);
            listed.slides << slide;
        }
    }
    return listed;
}

QStringList ShowSelection::songIds() const
{
    QStringList ids;
    for (const Slide &slide : m_slides) {
        if (!ids.contains(slide.first))
            ids << slide.first;
    }
    return ids;
}

void ShowSelection::selectAll(const QVariantList &current, const QVariantList &everything)
{
    const Listed item = read(current);
    const Listed all = read(everything);
    const auto isSelected = [this](const Listed &listed) {
        return m_lookup == QSet<Slide>(listed.slides.cbegin(), listed.slides.cend());
    };
    const bool widen = item.slides.isEmpty() || isSelected(item) || isSelected(all);
    const Listed &next = widen ? all : item;
    set(next.slides, next.skipped);
}

void ShowSelection::toggle(const QString &songId, const QString &slideKey)
{
    if (slideKey.isEmpty())
        return;
    const Slide slide{songId, slideKey};
    QList<Slide> next = m_slides;
    if (!next.removeOne(slide))
        next << slide;
    set(next, m_skipped);
}

void ShowSelection::clear()
{
    set({}, 0);
}

bool ShowSelection::clicked(const QString &songId, const QString &slideKey, int modifiers)
{
    if (modifiers & Qt::ControlModifier) {   // ⌘ on macOS
        toggle(songId, slideKey);
        return true;
    }
    clear();
    return false;
}

void ShowSelection::keepOnly(const QVariantList &listed)
{
    const Listed kept = read(listed);
    const QSet<Slide> known(kept.slides.cbegin(), kept.slides.cend());
    QList<Slide> next = m_slides;
    next.removeIf([&known](const Slide &slide) { return !known.contains(slide); });
    set(next, m_skipped);
}

bool ShowSelection::contains(const QString &songId, const QString &slideKey) const
{
    return m_lookup.contains({songId, slideKey});
}

QStringList ShowSelection::keysOf(const QString &songId) const
{
    QStringList keys;
    for (const Slide &slide : m_slides) {
        if (slide.first == songId)
            keys << slide.second;
    }
    return keys;
}

QVariantMap ShowSelection::keysBySong() const
{
    QVariantMap songs;
    for (const QString &id : songIds())
        songs.insert(id, keysOf(id));
    return songs;
}

void ShowSelection::set(const QList<Slide> &slides, int skipped)
{
    const int left = slides.isEmpty() ? 0 : skipped;   // with nothing selected, there's nothing to explain
    if (slides == m_slides && left == m_skipped)
        return;
    m_slides = slides;
    m_lookup = QSet<Slide>(slides.cbegin(), slides.cend());
    m_skipped = left;
    ++m_revision;
    emit changed();
}
