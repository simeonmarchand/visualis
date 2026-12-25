#include "live/propstate.h"

#include <algorithm>
#include <utility>

namespace visualis {

MediaCheck checkPropPicture(const Prop &prop, const MediaCheckFn &check)
{
    MediaCheck media = check ? check(prop.media) : MediaCheck{};
    if (media.ok() && media.kind != MediaAsset::Kind::Image) {
        media.status = MediaStatus::Undecodable;
        media.message = QStringLiteral("It's a video, not a picture.");
    }
    return media;
}

LiveProp liveProp(Prop prop, const MediaCheckFn &check)
{
    prop.extra = {};
    LiveProp live{prop, {}};
    if (live.isPicture()) {
        if (const MediaCheck media = checkPropPicture(prop, check); media.ok()) {
            live.picture = media.path;
            live.pictureSize = media.size;
        }
    }
    return live;
}

PropState::PropState(QObject *parent)
    : QAbstractListModel(parent)
{
}

QVariant PropState::data(const QModelIndex &index, int role) const
{
    if (role != LiveRole || !checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    return QVariant::fromValue(m_live[index.row()]);
}

qsizetype PropState::rowOf(const QUuid &id) const
{
    const auto up = std::ranges::find(m_live, id, [](const LiveProp &p) { return p.prop.id; });
    return up == m_live.cend() ? -1 : up - m_live.cbegin();
}

qsizetype PropState::savedRow(const QUuid &id) const
{
    return std::ranges::find(m_saved, id, &Prop::id) - m_saved.cbegin();
}

void PropState::setSaved(const PropList &saved)
{
    m_saved = saved;
    bool moved = false;
    for (int row = 1; row < count(); ++row) {
        const qsizetype place = savedRow(m_live[row].prop.id);
        int to = row;
        while (to > 0 && savedRow(m_live[to - 1].prop.id) > place)
            --to;
        if (to == row)
            continue;
        beginMoveRows({}, row, row, {}, to);
        m_live.move(row, to);
        endMoveRows();
        moved = true;
    }
    if (moved)
        emit changed();
}

void PropState::recheckPictures()
{
    bool any = false;
    for (int row = 0; row < count(); ++row) {
        if (!m_live[row].isPicture() || !m_live[row].picture.isEmpty())
            continue;
        const LiveProp now = liveProp(m_live[row].prop, m_check);
        if (now.picture.isEmpty())
            continue;
        m_live[row] = now;
        emit dataChanged(index(row), index(row));
        any = true;
    }
    if (any)
        emit changed();
}

bool PropState::toggle(const QUuid &id)
{
    return takeOff(id) || putUp(id);
}

bool PropState::putUp(const QUuid &id)
{
    const qsizetype saved = savedRow(id);
    if (rowOf(id) >= 0 || saved == m_saved.size())
        return false;
    const auto above = std::ranges::find_if(std::as_const(m_live), [&](const LiveProp &p) { return savedRow(p.prop.id) > saved; });
    const int row = int(above - m_live.cbegin());
    beginInsertRows({}, row, row);
    m_live.insert(row, liveProp(m_saved[saved], m_check));
    endInsertRows();
    emit changed();
    return true;
}

bool PropState::takeOff(const QUuid &id)
{
    const int row = int(rowOf(id));
    if (row < 0)
        return false;
    beginRemoveRows({}, row, row);
    m_live.removeAt(row);
    endRemoveRows();
    emit changed();
    return true;
}

void PropState::clear()
{
    if (m_live.isEmpty())
        return;
    beginRemoveRows({}, 0, count() - 1);
    m_live.clear();
    endRemoveRows();
    emit changed();
}

void PropState::applyEdit(const Prop &prop)
{
    const int row = int(rowOf(prop.id));
    if (row < 0)
        return;
    LiveProp now = liveProp(prop, m_check);
    // The same picture stays as it was found, because another library may be open by now.
    if (now.isPicture() && now.picture.isEmpty() && prop.media == m_live[row].prop.media) {
        now.picture = m_live[row].picture;
        now.pictureSize = m_live[row].pictureSize;
    }
    if (now == m_live[row])
        return;
    m_live[row] = now;
    emit dataChanged(index(row), index(row));
    emit changed();
}

void PropState::restore(const PropList &props)
{
    clear();
    if (props.isEmpty())
        return;
    beginInsertRows({}, 0, int(props.size()) - 1);
    for (const Prop &prop : props)
        m_live << liveProp(prop, m_check);
    endInsertRows();
    emit changed();
}

bool PropState::drawsSomething() const
{
    return std::ranges::any_of(m_live, &LiveProp::drawsSomething);
}

QStringList PropState::upIds() const
{
    QStringList ids;
    for (const LiveProp &up : m_live)
        ids << up.prop.id.toString(QUuid::WithoutBraces);
    return ids;
}

QString whyPropsUse(const PropState &props, const QUuid &asset)
{
    const auto up = std::ranges::find_if(props.live(), [&asset](const LiveProp &p) { return p.isPicture() && p.prop.media == asset; });
    return up == props.live().cend()
               ? QString()
               : QStringLiteral("it's on screen in the prop \u201c%1\u201d. Take the prop off before deleting it.").arg(up->prop.name);
}

} // namespace visualis
