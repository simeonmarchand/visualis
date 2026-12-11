#include "library/grouplibrary.h"

#include "library/songlibrary.h"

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
    : QObject(songs)
    , m_songs(songs)
    , m_groups(builtInGroups())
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
    const Library *lib = library();
    const QString json = lib ? lib->setting(kSettingKey) : QString();
    QStringList warnings;
    m_groups = json.isEmpty() ? builtInGroups() : groupListFromJson(json, &warnings);
    for (const QString &w : std::as_const(warnings))
        qCWarning(lcGroups).noquote() << w;
    emit groupsChanged();
}

QVariantList GroupLibrary::entries() const
{
    QVariantList out;
    for (const GroupPreset &p : m_groups)
        out << QVariantMap{{"name", p.name}, {"color", p.color}, {"hotKey", p.hotKey}};
    return out;
}

QString GroupLibrary::hotKeyFor(const QString &label) const
{
    return groupHotKey(m_groups, label);
}

bool GroupLibrary::refuse(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
    return false;
}

bool GroupLibrary::nameTaken(const QString &name, int except) const
{
    for (int i = 0; i < m_groups.size(); ++i) {
        if (i != except && m_groups[i].name.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

bool GroupLibrary::save(const GroupList &next)
{
    Library *lib = library();
    if (!lib)
        return refuse(QStringLiteral("The library isn't open, so the group list can't be changed."));
    const Library::WriteNow w = lib->setSetting(kSettingKey, groupListToJson(next));
    if (!w.ok()) {
        return refuse(w.busy() ? QStringLiteral("Couldn't save the group list: the library is in use by another "
                                                "program. Try again.")
                               : QStringLiteral("Couldn't save the group list: %1").arg(w.error));
    }
    m_groups = next;
    if (!m_report.isEmpty()) {
        m_report.clear();
        emit reportChanged();
    }
    emit groupsChanged();
    return true;
}

bool GroupLibrary::setName(int index, const QString &name)
{
    if (index < 0 || index >= m_groups.size())
        return refuse(QStringLiteral("There's no group %1 in the list.").arg(index + 1));
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return refuse(QStringLiteral("A group needs a name."));
    if (nameTaken(trimmed, index))
        return refuse(QStringLiteral("There's already a group named \"%1\".").arg(trimmed));
    GroupList next = m_groups;
    next[index].name = trimmed;
    return save(next);
}

bool GroupLibrary::setColor(int index, const QString &color)
{
    if (index < 0 || index >= m_groups.size())
        return refuse(QStringLiteral("There's no group %1 in the list.").arg(index + 1));
    const QColor c(color);
    if (!color.isEmpty() && !c.isValid())
        return refuse(QStringLiteral("\"%1\" isn't a color.").arg(color));
    GroupList next = m_groups;
    next[index].color = color.isEmpty() ? QString() : c.name().toUpper();
    return save(next);
}

bool GroupLibrary::setHotKey(int index, const QString &key)
{
    if (index < 0 || index >= m_groups.size())
        return refuse(QStringLiteral("There's no group %1 in the list.").arg(index + 1));
    const QString letter = normalizedHotKey(key);
    if (letter.isEmpty() && !key.trimmed().isEmpty())
        return refuse(QStringLiteral("A hot key is one letter, A to Z."));
    GroupList next = m_groups;
    next[index].hotKey = letter;
    return save(next);
}

int GroupLibrary::add()
{
    QString name = QStringLiteral("New Group");
    for (int n = 2; nameTaken(name, -1); ++n)
        name = QStringLiteral("New Group %1").arg(n);
    GroupList next = m_groups;
    next << GroupPreset{name, {}, {}};
    return save(next) ? int(next.size()) - 1 : -1;
}

bool GroupLibrary::remove(int index)
{
    if (index < 0 || index >= m_groups.size())
        return refuse(QStringLiteral("There's no group %1 in the list.").arg(index + 1));
    GroupList next = m_groups;
    next.removeAt(index);
    return save(next);
}
