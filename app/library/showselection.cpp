#include "showselection.h"

#include <algorithm>
#include <cstdlib>

ShowSelection::Slide ShowSelection::slideOf(const QVariant &map)
{
    const QVariantMap fields = map.toMap();
    return {fields.value(QStringLiteral("songId")).toString(), fields.value(QStringLiteral("slideKey")).toString()};
}

ShowSelection::Listed ShowSelection::read(const QVariantList &maps)
{
    Listed listed;
    QSet<Slide> seen;
    for (const QVariant &v : maps) {
        const Slide slide = slideOf(v);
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

void ShowSelection::reset()
{
    m_lastClick.reset();
    clear();
}

bool ShowSelection::clicked(const QString &songId, const QString &slideKey, int item, int index, int modifiers)
{
    if ((modifiers & Qt::ShiftModifier) && !(modifiers & Qt::ControlModifier)) {
        emit rangeRequested(item, index);
        return true;
    }
    m_lastClick = Click{{songId, slideKey}, item, index};
    if (modifiers & Qt::ControlModifier) {   // ⌘ on macOS
        toggle(songId, slideKey);
        return true;
    }
    clear();
    return false;
}

void ShowSelection::selectTo(const QVariantList &items, int item, int index)
{
    QVariantList listed;
    qsizetype start = -1, copy = -1, end = -1;
    for (int i = 0; i < items.size(); ++i) {
        const QVariantList slides = items[i].toList();
        for (int j = 0; j < slides.size(); ++j) {
            const qsizetype place = listed.size() + j;
            if (i == item && j == index)
                end = place;
            if (!m_lastClick || slideOf(slides[j]) != m_lastClick->slide)
                continue;
            if (i == m_lastClick->item && j == m_lastClick->index)
                start = place;
            else if (copy < 0 && !m_lastClick->slide.second.isEmpty())
                copy = place;   // where the slide is now, if it moved since the click
        }
        listed += slides;
    }
    if (end < 0)
        return;
    if (start < 0)
        start = copy;
    if (start < 0) {
        start = end;
        m_lastClick = Click{slideOf(listed[end]), item, index};
    }
    const Listed range = read(listed.mid(std::min(start, end), std::abs(end - start) + 1));
    set(range.slides, range.skipped);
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
