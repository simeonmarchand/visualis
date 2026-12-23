#include "live/slidelabels.h"

#include "library/hexcolor.h"
#include "template/overrides.h"

#include <QQmlEngine>

using namespace visualis;

SlideLabels::SlideLabels(SongLibrary *songs, QObject *parent)
    : SavedListModelOf(songs, savedSlideLabels(), parent)
{
    // This is connected before any binding, so a binding reads the new revision.
    connect(this, &SavedListModel::listChanged, this, [this] { ++m_revision; });
}

SlideLabels *SlideLabels::create(QQmlEngine *qml, QJSEngine *)
{
    return new SlideLabels(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

int SlideLabels::maxNameLength()
{
    return overrides::kMaxSlideLabelNameLength;
}

QVariant SlideLabels::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= items().size())
        return {};
    const SlideLabel &label = items()[index.row()];
    switch (role) {
    case IdRole: return label.id.toString(QUuid::WithoutBraces);
    case NameRole: return label.name;
    case ColorRole: return label.color;
    default: return {};
    }
}

QHash<int, QByteArray> SlideLabels::roleNames() const
{
    return {{IdRole, "labelId"}, {NameRole, "name"}, {ColorRole, "color"}};
}

QVariantList SlideLabels::entries() const
{
    QVariantList entries;
    for (const SlideLabel &label : items())
        entries << QVariantMap{{QStringLiteral("id"), label.id.toString(QUuid::WithoutBraces)},
                               {QStringLiteral("name"), label.name}, {QStringLiteral("color"), label.color}};
    return entries;
}

QVariantMap SlideLabels::shown(const QVariantMap &label) const
{
    if (label.isEmpty())
        return {};
    const qsizetype row = rowOf(label.value(QStringLiteral("id")).toString());
    if (row < 0)
        return {{QStringLiteral("name"), label.value(QStringLiteral("name"))}, {QStringLiteral("color"), QString()}};
    return {{QStringLiteral("name"), items()[row].name}, {QStringLiteral("color"), items()[row].color}};
}

bool SlideLabels::hasName(const QString &name, qsizetype exceptRow) const
{
    for (qsizetype i = 0; i < items().size(); ++i) {
        if (i != exceptRow && items()[i].name.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

bool SlideLabels::change(qsizetype row, const std::function<void(SlideLabel &)> &edit)
{
    QList<SlideLabel> next = items();
    edit(next[row]);
    return commit(next);
}

bool SlideLabels::add()
{
    if (!refresh())
        return false;
    QString name = tr("New Label");
    for (int n = 2; hasName(name); ++n)
        name = tr("New Label %1").arg(n);
    return commit(items() + QList<SlideLabel>{{QUuid::createUuid(), name, {}, {}}});
}

bool SlideLabels::setName(const QString &id, const QString &name)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const std::optional<QString> usable = overrides::slideLabelName(name);
    if (!usable)
        return refuse(tr("A slide label needs a name, up to %1 characters.").arg(maxNameLength()));
    if (hasName(*usable, row))
        return refuse(tr("There's already a slide label named \"%1\".").arg(*usable));
    return change(row, [&](SlideLabel &label) { label.name = *usable; });
}

bool SlideLabels::setColor(const QString &id, const QString &color)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const std::optional<QString> usable = storedColor(color);
    if (!usable)
        return refuse(tr("\"%1\" isn't a color.").arg(color));
    return change(row, [&](SlideLabel &label) { label.color = *usable; });
}
