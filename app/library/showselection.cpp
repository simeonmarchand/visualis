#include "showselection.h"

#include <algorithm>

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

std::optional<qsizetype> ShowSelection::rangeStart(const QVariantList &listed, std::optional<qsizetype> clicked) const
{
    if (!m_lastClick)
        return std::nullopt;
    const auto isClickedSlide = [this](const QVariant &map) { return slideOf(map) == m_lastClick->slide; };
    if (clicked && isClickedSlide(listed[*clicked]))
        return clicked;
    if (m_lastClick->slide.second.isEmpty())
        return std::nullopt;   // it wasn't a song slide, so nothing tells it from the others
    const auto moved = std::find_if(listed.cbegin(), listed.cend(), isClickedSlide);
    return moved == listed.cend() ? std::nullopt : std::optional(moved - listed.cbegin());
}

void ShowSelection::selectTo(const QVariantList &items, int item, int index)
{
    QVariantList listed;
    QList<qsizetype> itemStarts;
    for (const QVariant &slides : items) {
        itemStarts << listed.size();
        listed += slides.toList();
    }
    itemStarts << listed.size();
    const auto placeOf = [&itemStarts](int item, int index) -> std::optional<qsizetype> {
        if (item < 0 || item >= itemStarts.size() - 1 || index < 0 || itemStarts[item] + index >= itemStarts[item + 1])
            return std::nullopt;
        return itemStarts[item] + index;
    };

    const std::optional<qsizetype> end = placeOf(item, index);
    if (!end)
        return;
    std::optional<qsizetype> start = rangeStart(listed, m_lastClick ? placeOf(m_lastClick->item, m_lastClick->index)
                                                                    : std::nullopt);
    if (!start) {
        start = end;
        m_lastClick = Click{slideOf(listed[*end]), item, index};
    }
    const auto [first, last] = std::minmax(*start, *end);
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
