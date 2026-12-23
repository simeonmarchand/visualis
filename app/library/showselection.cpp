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

bool ShowSelection::clicked(const QString &songId, const QString &slideKey, const QString &itemId, int index, int modifiers)
{
    if ((modifiers & Qt::ShiftModifier) && !(modifiers & Qt::ControlModifier)) {
        emit rangeRequested(itemId, index);
        return true;
    }
    m_lastClick = Click{{songId, slideKey}, itemId, index};
    if (modifiers & Qt::ControlModifier) {   // ⌘ on macOS
        toggle(songId, slideKey);
        return true;
    }
    clear();
    return false;
}

std::optional<qsizetype> ShowSelection::rangeStart(const QVariantList &listed, const QHash<QString, Span> &spans) const
{
    if (!m_lastClick)
        return std::nullopt;
    const auto isClickedSlide = [this](const QVariant &map) { return slideOf(map) == m_lastClick->slide; };
    const bool itemListed = spans.contains(m_lastClick->itemId);
    const Span span = spans.value(m_lastClick->itemId, {0, listed.size()});
    const qsizetype clicked = itemListed ? span.first + m_lastClick->index : 0;
    if (m_lastClick->slide.second.isEmpty()) {
        // It wasn't a song slide, so only its place tells it from the others.
        const bool same = itemListed && m_lastClick->index < span.count && isClickedSlide(listed[clicked]);
        return same ? std::optional(clicked) : std::nullopt;
    }
    std::optional<qsizetype> nearest;
    for (qsizetype i = span.first; i < span.first + span.count; ++i) {
        // Of two at the same distance, the later one, since a slide is more often added than removed.
        if (isClickedSlide(listed[i]) && (!nearest || std::abs(i - clicked) <= std::abs(*nearest - clicked)))
            nearest = i;
    }
    return nearest;
}

void ShowSelection::selectTo(const QStringList &itemIds, const QVariantList &items, const QString &itemId, int index)
{
    QVariantList listed;
    QHash<QString, Span> spans;
    for (qsizetype i = 0; i < std::min(itemIds.size(), items.size()); ++i) {
        const QVariantList slides = items[i].toList();
        spans.insert(itemIds[i], {listed.size(), slides.size()});
        listed += slides;
    }
    const Span span = spans.value(itemId);
    if (index < 0 || index >= span.count)
        return;
    const qsizetype end = span.first + index;
    std::optional<qsizetype> start = rangeStart(listed, spans);
    if (!start) {
        start = end;
        m_lastClick = Click{slideOf(listed[end]), itemId, index};
    }
    const auto [first, last] = std::minmax(*start, end);
    const Listed range = read(listed.mid(first, last - first + 1));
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
