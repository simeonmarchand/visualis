#include "library/servicegridmodel.h"

#include <algorithm>

namespace {
QString itemId(const QVariant &item)
{
    return item.toMap().value("id").toString();
}
} // namespace

ServiceGridModel::ServiceGridModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void ServiceGridModel::setServices(ServiceList *services)
{
    if (m_services == services)
        return;
    if (m_services)
        disconnect(m_services, nullptr, this, nullptr);
    m_services = services;
    if (m_services) {
        connect(m_services, &ServiceList::serviceChanged, this, [this] { show(read()); });
        connect(m_services, &ServiceList::collapsedChanged, this, [this] { show(read()); });
    }
    show(read());
    emit servicesChanged();
}

void ServiceGridModel::setColumns(int columns)
{
    columns = std::max(columns, 1);
    if (m_shown.columns == columns)
        return;
    Snapshot next = m_shown;
    next.columns = columns;
    show(next);
    emit columnsChanged();
}

ServiceGridModel::Snapshot ServiceGridModel::read() const
{
    Snapshot s;
    s.columns = m_shown.columns;
    if (!m_services)
        return s;
    s.items = m_services->items();
    for (int i = 0; i < s.items.size(); ++i)
        s.slides << m_services->slidesFor(i);
    const QStringList collapsed = m_services->collapsed();
    s.collapsed = QSet<QString>(collapsed.cbegin(), collapsed.cend());
    return s;
}

QList<ServiceGridModel::Row> ServiceGridModel::pack(const Snapshot &snapshot)
{
    QList<Row> rows;
    for (int i = 0; i < snapshot.items.size(); ++i) {
        const QString id = itemId(snapshot.items[i]);
        rows << Row{id, i, -1};
        if (snapshot.collapsed.contains(id))
            continue;
        for (int first = 0; first < snapshot.slides[i].size(); first += snapshot.columns)
            rows << Row{id, i, first};
    }
    return rows;
}

void ServiceGridModel::show(Snapshot next)
{
    const QList<Row> rows = pack(next);
    const auto same = [](const Row &a, const Row &b) { return a.itemId == b.itemId && a.firstSlide == b.firstSlide; };
    const qsizetype common = std::min(m_rows.size(), rows.size());
    qsizetype prefix = 0;
    while (prefix < common && same(m_rows[prefix], rows[prefix]))
        ++prefix;
    qsizetype suffix = 0;
    while (suffix < common - prefix && same(m_rows[m_rows.size() - 1 - suffix], rows[rows.size() - 1 - suffix]))
        ++suffix;

    if (const qsizetype gone = m_rows.size() - prefix - suffix; gone > 0) {
        beginRemoveRows({}, int(prefix), int(prefix + gone - 1));
        m_rows.remove(prefix, gone);
        endRemoveRows();
    }
    // Only rows both snapshots have are left, so they can move to the next one, where their
    // item may sit at another index.
    m_shown = std::move(next);
    for (qsizetype i = 0; i < prefix; ++i)
        m_rows[i].item = rows[i].item;
    for (qsizetype i = 1; i <= suffix; ++i)
        m_rows[m_rows.size() - i].item = rows[rows.size() - i].item;
    if (const qsizetype added = rows.size() - prefix - suffix; added > 0) {
        beginInsertRows({}, int(prefix), int(prefix + added - 1));
        m_rows = m_rows.first(prefix) + rows.mid(prefix, added) + m_rows.last(suffix);
        endInsertRows();
    }
    // A kept row's item may have new slides, a new title or a new index.
    if (prefix > 0)
        emit dataChanged(index(0), index(int(prefix) - 1));
    if (suffix > 0)
        emit dataChanged(index(int(m_rows.size() - suffix)), index(int(m_rows.size()) - 1));
}

int ServiceGridModel::rowOf(int itemIndex, int liveIndex) const
{
    if (itemIndex < 0 || itemIndex >= m_shown.items.size() || liveIndex < -1)
        return -1;
    if (liveIndex == -1)
        return rowOfTile(itemIndex, -1);
    const QVariantList &slides = m_shown.slides[itemIndex];
    for (int tile = 0; tile < slides.size(); ++tile) {
        if (slides[tile].toMap().value("liveIndex").toInt() == liveIndex)
            return rowOfTile(itemIndex, tile);
    }
    return -1;
}

QVariantMap ServiceGridModel::findSlide(const QString &songId, const QString &slideKey) const
{
    if (songId.isEmpty() || slideKey.isEmpty())
        return {};
    for (const Row &row : m_rows) {
        if (row.firstSlide != 0)
            continue;   // one row per item that isn't collapsed
        const QVariantList &slides = m_shown.slides[row.item];
        for (int tile = 0; tile < slides.size(); ++tile) {
            const QVariantMap slide = slides[tile].toMap();
            if (slide.value("songId").toString() == songId && slide.value("slideKey").toString() == slideKey)
                return {{"itemIndex", row.item}, {"slide", slide}, {"row", rowOfTile(row.item, tile)}};
        }
    }
    return {};
}

int ServiceGridModel::firstRowOf(int itemIndex) const
{
    const int first = rowOfTile(itemIndex, 0);
    return first >= 0 ? first : rowOfTile(itemIndex, -1);
}

int ServiceGridModel::rowOfTile(int itemIndex, int tile) const
{
    if (itemIndex < 0 || itemIndex >= m_shown.items.size() || tile < -1 || tile >= m_shown.slides[itemIndex].size())
        return -1;
    for (int row = 0; row < m_rows.size(); ++row) {
        if (m_rows[row].item != itemIndex)
            continue;
        if (tile == -1 || m_shown.collapsed.contains(m_rows[row].itemId))
            return row;
        return row + 1 + tile / m_shown.columns;
    }
    return -1;
}

int ServiceGridModel::itemIndexAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows[row].item : -1;
}

int ServiceGridModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant ServiceGridModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const Row &row = m_rows[index.row()];
    const QVariantList &slides = m_shown.slides[row.item];
    switch (role) {
    case RowTypeRole:
        return row.firstSlide < 0 ? QStringLiteral("header") : QStringLiteral("slides");
    case ItemIndexRole:
        return row.item;
    case ItemRole:
        return m_shown.items[row.item];
    case CollapsedRole:
        return m_shown.collapsed.contains(row.itemId);
    case SlideCountRole:
        return int(slides.size());
    case LiveSlideCountRole:
        return int(std::ranges::count_if(slides, [](const QVariant &s) {
            return s.toMap().value("liveIndex").toInt() >= 0;
        }));
    case FirstSlideRole:
        return row.firstSlide;
    case SlidesRole:
        return row.firstSlide < 0 ? QVariantList() : slides.mid(row.firstSlide, m_shown.columns);
    case LastRowRole:
        return row.firstSlide >= 0 && row.firstSlide + m_shown.columns >= slides.size();
    default:
        return {};
    }
}

QHash<int, QByteArray> ServiceGridModel::roleNames() const
{
    return {{RowTypeRole, "rowType"},     {ItemIndexRole, "itemIndex"},   {ItemRole, "item"},
            {CollapsedRole, "collapsed"}, {SlideCountRole, "slideCount"}, {LiveSlideCountRole, "liveSlideCount"},
            {FirstSlideRole, "firstSlide"}, {SlidesRole, "slides"},         {LastRowRole, "lastRow"}};
}
