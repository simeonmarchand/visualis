#pragma once

#include <QList>

#include <algorithm>

// How many items at each end of a list stay when the list changes. A model removes the rows in between
// and inserts the new ones, so a view keeps its scroll position and a field keeps its focus.
struct KeptEnds {
    qsizetype first = 0;
    qsizetype last = 0;   // never overlaps `first`, in either list
};

// `same` says whether an old and a new item are the same row, even if the row's contents changed.
template <typename T, typename Same>
KeptEnds keptEnds(const QList<T> &was, const QList<T> &now, Same same)
{
    const qsizetype common = std::min(was.size(), now.size());
    KeptEnds kept;
    while (kept.first < common && same(was[kept.first], now[kept.first]))
        ++kept.first;
    while (kept.last < common - kept.first && same(was[was.size() - 1 - kept.last], now[now.size() - 1 - kept.last]))
        ++kept.last;
    return kept;
}
