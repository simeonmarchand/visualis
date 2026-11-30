#include "library/servicegridmodel.h"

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
        connect(m_services, &ServiceList::serviceChanged, this, &ServiceGridModel::reload);
        connect(m_services, &ServiceList::collapsedChanged, this, &ServiceGridModel::repack);
    }
    reload();
    emit servicesChanged();
}

void ServiceGridModel::setColumns(int columns)
{
    columns = std::max(columns, 1);
    if (m_columns == columns)
        return;
    m_columns = columns;
    repack();
    emit columnsChanged();
}

void ServiceGridModel::reload()
{
    m_items = m_services ? m_services->items() : QVariantList();
    m_slides.clear();
    for (int i = 0; i < m_items.size(); ++i)
        m_slides << m_services->slidesFor(i);
    repack();
}

void ServiceGridModel::repack()
{
    const QStringList collapsed = m_services ? m_services->collapsed() : QStringList();
    m_collapsed = QSet<QString>(collapsed.cbegin(), collapsed.cend());
    QList<Row> rows;
    m_headerRows.clear();
    for (int i = 0; i < m_items.size(); ++i) {
        const QString id = m_items[i].toMap().value("id").toString();
        m_headerRows << int(rows.size());
        rows << Row{id, i, -1};
        if (m_collapsed.contains(id))
            continue;
        for (int first = 0; first < m_slides[i].size(); first += m_columns)
            rows << Row{id, i, first};
    }

    const auto same = [](const Row &a, const Row &b) { return a.itemId == b.itemId && a.firstSlide == b.firstSlide; };
    const qsizetype common = std::min(m_rows.size(), rows.size());
    qsizetype prefix = 0;
    while (prefix < common && same(m_rows[prefix], rows[prefix]))
        ++prefix;
    qsizetype suffix = 0;
    while (suffix < common - prefix && same(m_rows[m_rows.size() - 1 - suffix], rows[rows.size() - 1 - suffix]))
        ++suffix;
    // The rows kept may sit at another item index now; data() reads the new caches already.
    for (qsizetype i = 0; i < prefix; ++i)
        m_rows[i].item = rows[i].item;
    for (qsizetype i = 1; i <= suffix; ++i)
        m_rows[m_rows.size() - i].item = rows[rows.size() - i].item;

    if (const qsizetype gone = m_rows.size() - prefix - suffix; gone > 0) {
        beginRemoveRows({}, int(prefix), int(prefix + gone - 1));
        m_rows.remove(prefix, gone);
        endRemoveRows();
    }
    if (const qsizetype added = rows.size() - prefix - suffix; added > 0) {
        beginInsertRows({}, int(prefix), int(prefix + added - 1));
        m_rows = m_rows.first(prefix) + rows.mid(prefix, added) + m_rows.last(suffix);
        endInsertRows();
    }
    // A kept row's item may have new slides, a new title or a new index.
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1));
}

int ServiceGridModel::rowOf(int itemIndex, int slideIndex) const
{
    if (itemIndex < 0 || itemIndex >= m_headerRows.size() || slideIndex < -1
        || slideIndex >= m_slides[itemIndex].size())
        return -1;
    const int header = m_headerRows[itemIndex];
    if (slideIndex == -1 || m_collapsed.contains(m_items[itemIndex].toMap().value("id").toString()))
        return header;
    return header + 1 + slideIndex / m_columns;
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
    if (row.item >= m_items.size())   // a row on its way out, while the caches are already new
        return {};
    const QVariantList &slides = m_slides[row.item];
    switch (role) {
    case RowTypeRole:
        return row.firstSlide < 0 ? QStringLiteral("header") : QStringLiteral("slides");
    case ItemIndexRole:
        return row.item;
    case ItemRole:
        return m_items[row.item];
    case CollapsedRole:
        return m_collapsed.contains(m_items[row.item].toMap().value("id").toString());
    case SlideCountRole:
        return int(slides.size());
    case FirstSlideRole:
        return row.firstSlide;
    case SlidesRole:
        return row.firstSlide < 0 ? QVariantList() : slides.mid(row.firstSlide, m_columns);
    default:
        return {};
    }
}

QHash<int, QByteArray> ServiceGridModel::roleNames() const
{
    return {{RowTypeRole, "rowType"},     {ItemIndexRole, "itemIndex"},   {ItemRole, "item"},
            {CollapsedRole, "collapsed"}, {SlideCountRole, "slideCount"}, {FirstSlideRole, "firstSlide"},
            {SlidesRole, "slides"}};
}
