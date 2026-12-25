#include "library/grouplibrary.h"

#include "library/songlibrary.h"
#include "song/labels.h"

#include <QColor>
#include <QJSEngine>
#include <QLoggingCategory>
#include <QQmlEngine>

using namespace visualis;

Q_LOGGING_CATEGORY(lcGroups, "visualis.groups")

namespace {

const QString kSettingKey = QStringLiteral("group_list");

} // namespace

GroupLibrary::GroupLibrary(SongLibrary *songs)
    : QAbstractListModel(songs)
    , m_songs(songs)
    , m_setting(kSettingKey, [this] { read(); })
{
    connect(songs, &SongLibrary::libraryChanged, this, &GroupLibrary::reload);
    reload();
}

GroupLibrary *GroupLibrary::create(QQmlEngine *qml, QJSEngine *)
{
    GroupLibrary *groups = qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary")->groupLibrary();
    QJSEngine::setObjectOwnership(groups, QJSEngine::CppOwnership);   // SongLibrary's child
    return groups;
}

Library *GroupLibrary::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

void GroupLibrary::reload()
{
    m_setting.forgetProblem();
    read();
}

void GroupLibrary::read()
{
    std::optional<SavedGroups> saved = m_setting.read(library(), &groupListFromJson);
    if (!saved)
        return;   // the built-in list already stands in
    beginResetModel();
    setGroups(std::move(saved->groups));
    m_skipped = saved->skipped;
    endResetModel();
    setReport({});
    if (!readProblem().isEmpty())
        qCWarning(lcGroups).noquote() << "The group list couldn't be read, so the built-in one is used:" << readProblem();
    for (const QString &w : std::as_const(saved->warnings))
        qCWarning(lcGroups).noquote() << w;
    emit groupsChanged();
}

void GroupLibrary::setGroups(GroupList next)
{
    m_groups = GroupMatcher(std::move(next));
    ++m_revision;
}

int GroupLibrary::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(groups().size());
}

QVariant GroupLibrary::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= groups().size())
        return {};
    const GroupPreset &p = groups()[index.row()];
    switch (role) {
    case NameRole: return p.name;
    case ColorRole: return p.color;
    case HotKeyRole: return p.hotKey;
    default: return {};
    }
}

QHash<int, QByteArray> GroupLibrary::roleNames() const
{
    return {{NameRole, "name"}, {ColorRole, "color"}, {HotKeyRole, "hotKey"}};
}

QStringList GroupLibrary::names() const
{
    QStringList out;
    out.reserve(groups().size());
    for (const GroupPreset &p : groups())
        out << p.name;
    return out;
}

QString GroupLibrary::hotKeyFor(const QString &label) const
{
    return m_groups.hotKey(label);
}

void GroupLibrary::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}

bool GroupLibrary::refuse(const QString &why)
{
    setReport(why);
    return false;
}

bool GroupLibrary::write(const GroupList &next)
{
    Library *lib = library();
    if (!lib)
        return refuse(QStringLiteral("The library isn't open, so the group list can't be changed."));
    if (!readProblem().isEmpty()) {
        read();
        return refuse(readProblem().isEmpty()
                          ? QStringLiteral("Your group list can be read again and is shown now. Make the change again.")
                          : QStringLiteral("Your group list couldn't be read, so it can't be changed: %1").arg(readProblem()));
    }
    const Library::WriteNow w = lib->setSetting(kSettingKey, groupListToJson(next, m_skipped));
    if (!w.ok()) {
        return refuse(w.busy() ? QStringLiteral("Couldn't save the group list: the library is in use by another "
                                                "program. Try again.")
                               : QStringLiteral("Couldn't save the group list: %1").arg(w.error));
    }
    setReport({});
    return true;
}

bool GroupLibrary::startOver()
{
    using Outcome = GuardedSetting::StartOver::Outcome;
    const GuardedSetting::StartOver result = m_setting.startOver(library(), groupListToJson(builtInGroups()));
    if (result.outcome == Outcome::Failed)
        return refuse(QStringLiteral("Couldn't start over, so nothing was changed: %1").arg(result.error));
    reload();
    if (result.outcome == Outcome::Changed) {
        return refuse(readProblem().isEmpty()
                          ? QStringLiteral("Your group list can be read again and is shown now, so nothing was replaced.")
                          : QStringLiteral("Your saved group list changed in the meantime, so nothing was replaced."));
    }
    return true;
}

bool GroupLibrary::editEntry(int index, const std::function<void(GroupPreset &)> &change)
{
    if (index < 0 || index >= groups().size())
        return refuse(QStringLiteral("There's no group %1 in the list.").arg(index + 1));
    GroupList next = groups();
    change(next[index]);
    if (!write(next))
        return false;
    setGroups(std::move(next));
    emit dataChanged(this->index(index), this->index(index));
    emit groupsChanged();
    return true;
}

bool GroupLibrary::setName(int index, const QString &name)
{
    const QString trimmed = name.trimmed();
    if (parseLabel(trimmed).kind.isEmpty())
        return refuse(QStringLiteral("A group needs a name with a letter or number in it."));
    if (const qsizetype other = m_groups.sameAs(trimmed, index); other >= 0) {
        const QString existing = groups()[other].name;
        return refuse(existing.compare(trimmed, Qt::CaseInsensitive) == 0
                          ? QStringLiteral("There's already a group named \"%1\".").arg(existing)
                          : QStringLiteral("\"%1\" would match the same groups as \"%2\", which is already in the list.")
                                .arg(trimmed, existing));
    }
    return editEntry(index, [&](GroupPreset &p) { p.name = trimmed; });
}

bool GroupLibrary::setColor(int index, const QString &color)
{
    const QColor c(color);
    if (!color.isEmpty() && !c.isValid())
        return refuse(QStringLiteral("\"%1\" isn't a color.").arg(color));
    return editEntry(index, [&](GroupPreset &p) { p.color = color.isEmpty() ? QString() : c.name().toUpper(); });
}

bool GroupLibrary::setHotKey(int index, const QString &key)
{
    const QString letter = normalizedHotKey(key);
    if (letter.isEmpty() && !key.trimmed().isEmpty())
        return refuse(QStringLiteral("A hot key is one letter, A to Z."));
    return editEntry(index, [&](GroupPreset &p) { p.hotKey = letter; });
}

int GroupLibrary::add()
{
    QString name = QStringLiteral("New Group");
    for (int n = 2; m_groups.sameAs(name) >= 0; ++n)
        name = QStringLiteral("New Group %1").arg(n);
    GroupList next = groups();
    next << GroupPreset{name, {}, {}};
    if (!write(next))
        return -1;
    const int row = int(next.size()) - 1;
    beginInsertRows({}, row, row);
    setGroups(std::move(next));
    endInsertRows();
    emit groupsChanged();
    return row;
}

bool GroupLibrary::remove(int index)
{
    if (index < 0 || index >= groups().size())
        return refuse(QStringLiteral("There's no group %1 in the list.").arg(index + 1));
    // With no usable group left, the skipped entries would make the next read take the list for damaged.
    if (groups().size() == 1 && !m_skipped.isEmpty())
        return refuse(QStringLiteral("The last group can't be removed, because the list also has groups that this version "
                                     "of Visualis can't use. Add another group first."));
    GroupList next = groups();
    next.removeAt(index);
    if (!write(next))
        return false;
    beginRemoveRows({}, index, index);
    setGroups(std::move(next));
    endRemoveRows();
    emit groupsChanged();
    return true;
}
