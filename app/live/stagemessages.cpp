#include "live/stagemessages.h"

#include "library/library.h"
#include "library/songlibrary.h"

#include <QLoggingCategory>
#include <QQmlEngine>

using namespace visualis;

Q_LOGGING_CATEGORY(lcStageMessages, "visualis.stagemessages")

StageMessages::StageMessages(SongLibrary *songs, QObject *parent)
    : QAbstractListModel(parent)
    , m_songs(songs)
{
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
            sync();
            setReport({});   // a reason belongs to the library it happened in
        });
        connect(m_songs, &SongLibrary::itemsImported, this, &StageMessages::sync);
    }
    sync();
}

StageMessages *StageMessages::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageMessages(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

Library *StageMessages::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

void StageMessages::sync()
{
    const Library *lib = library();
    const QString stored = lib ? lib->setting(kStageMessagesSetting) : QString();
    if (stored == m_stored)
        return;
    const StageMessagesResult read = stored.isEmpty() ? StageMessagesResult{} : stageMessagesFromJson(stored);
    if (!read.error.isEmpty())
        qCWarning(lcStageMessages).noquote() << read.error;
    for (const QString &w : read.warnings)
        qCWarning(lcStageMessages).noquote() << w;
    beginResetModel();
    m_stored = stored;
    m_messages = read.messages;
    endResetModel();
    emit messagesChanged();
}

int StageMessages::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_messages.size());
}

QVariant StageMessages::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_messages.size())
        return {};
    const StageMessage &m = m_messages[index.row()];
    switch (role) {
    case IdRole: return m.id.toString(QUuid::WithoutBraces);
    case TextRole: return m.text;
    case ClearAfterRole: return m.clearAfter;
    default: return {};
    }
}

QHash<int, QByteArray> StageMessages::roleNames() const
{
    return {{IdRole, "messageId"}, {TextRole, "text"}, {ClearAfterRole, "clearAfter"}};
}

qsizetype StageMessages::indexOf(const QString &id) const
{
    const QUuid wanted = QUuid::fromString(id);
    for (qsizetype i = 0; i < m_messages.size(); ++i) {
        if (m_messages[i].id == wanted)
            return i;
    }
    return -1;
}

void StageMessages::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}

bool StageMessages::refuse(const QString &why)
{
    setReport(why);
    return false;
}

bool StageMessages::save(const StageMessageList &next)
{
    Library *lib = library();
    if (!lib)
        return refuse(tr("The library isn't open, so stage messages can't be changed."));
    const QString json = stageMessagesToJson(next);
    if (const Library::WriteNow w = lib->setSetting(kStageMessagesSetting, json); !w.ok()) {
        return refuse(w.busy() ? tr("Couldn't save the stage messages: the library is in use by another program. "
                                    "Try again.")
                               : tr("Couldn't save the stage messages: %1").arg(w.error));
    }
    m_stored = json;
    setReport({});
    return true;
}

bool StageMessages::add(const QString &text, int clearAfter)
{
    sync();
    const std::optional<QString> stored = stageMessageText(text);
    if (!stored)
        return refuse(tr("A stage message needs text, up to %1 characters.").arg(kMaxStageMessageLength));
    StageMessageList next = m_messages;
    next << StageMessage{QUuid::createUuid(), *stored, std::clamp(clearAfter, 0, kMaxStageMessageSeconds)};
    if (!save(next))
        return false;
    beginInsertRows({}, rowCount(), rowCount());
    m_messages = next;
    endInsertRows();
    emit messagesChanged();
    return true;
}

bool StageMessages::edit(const QString &id, const QString &text, int clearAfter)
{
    sync();
    const qsizetype row = indexOf(id);
    if (row < 0)
        return refuse(tr("That stage message is no longer in the list."));
    const std::optional<QString> stored = stageMessageText(text);
    if (!stored)
        return refuse(tr("A stage message needs text, up to %1 characters.").arg(kMaxStageMessageLength));
    StageMessageList next = m_messages;
    next[row].text = *stored;
    next[row].clearAfter = std::clamp(clearAfter, 0, kMaxStageMessageSeconds);
    if (!save(next))
        return false;
    m_messages = next;
    emit dataChanged(index(int(row)), index(int(row)));
    emit messagesChanged();
    return true;
}

bool StageMessages::move(const QString &id, int by)
{
    sync();
    const qsizetype from = indexOf(id);
    if (from < 0)
        return refuse(tr("That stage message is no longer in the list."));
    const qsizetype to = from + (by < 0 ? -1 : 1);
    if (by == 0 || to < 0 || to >= m_messages.size())
        return true;
    StageMessageList next = m_messages;
    next.move(from, to);
    if (!save(next))
        return false;
    // Qt takes the row the moved one goes before.
    beginMoveRows({}, int(from), int(from), {}, int(to > from ? to + 1 : to));
    m_messages = next;
    endMoveRows();
    emit messagesChanged();
    return true;
}

bool StageMessages::remove(const QString &id)
{
    sync();
    const qsizetype row = indexOf(id);
    if (row < 0)
        return refuse(tr("That stage message is no longer in the list."));
    StageMessageList next = m_messages;
    next.removeAt(row);
    if (!save(next))
        return false;
    beginRemoveRows({}, int(row), int(row));
    m_messages = next;
    endRemoveRows();
    emit messagesChanged();
    return true;
}

QString StageMessages::timeText(int seconds)
{
    const int minutes = seconds / 60, rest = seconds % 60;
    if (minutes == 0)
        return rest == 1 ? tr("1 second") : tr("%1 seconds").arg(rest);
    if (rest == 0)
        return minutes == 1 ? tr("1 minute") : tr("%1 minutes").arg(minutes);
    return tr("%1 min %2 s").arg(minutes).arg(rest);
}
