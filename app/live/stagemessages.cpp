#include "live/stagemessages.h"

#include "library/songlibrary.h"
#include "live/stagemessagestore.h"

#include <QLoggingCategory>
#include <QQmlEngine>

#include <algorithm>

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
    const StageMessagesResult saved = lib ? loadStageMessages(*lib) : StageMessagesResult{};
    if (saved == m_saved)
        return;
    if (!saved.error.isEmpty())
        qCWarning(lcStageMessages).noquote() << saved.error;
    for (const QString &w : saved.warnings)
        qCWarning(lcStageMessages).noquote() << w;
    show(saved);
}

bool StageMessages::refresh()
{
    const Library *lib = library();
    if (!lib)
        return refuse(tr("The library isn't open, so stage messages can't be changed."));
    const StageMessagesResult saved = loadStageMessages(*lib);
    if (!saved.error.isEmpty()) {
        qCWarning(lcStageMessages).noquote() << saved.error;
        return refuse(saved.error);
    }
    if (saved != m_saved)
        show(saved);
    return true;
}

void StageMessages::show(const StageMessagesResult &saved)
{
    const QString before = report();
    beginResetModel();
    m_saved = saved;
    endResetModel();
    emit messagesChanged();
    if (report() != before)
        emit reportChanged();
}

int StageMessages::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_saved.messages.size());
}

QVariant StageMessages::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_saved.messages.size())
        return {};
    const StageMessage &m = m_saved.messages[index.row()];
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

qsizetype StageMessages::find(const QString &id)
{
    if (!refresh())
        return -1;
    const QUuid wanted = QUuid::fromString(id);
    const StageMessageList &list = messages();
    const auto found = std::find_if(list.cbegin(), list.cend(), [&wanted](const StageMessage &m) { return m.id == wanted; });
    if (found != list.cend())
        return found - list.cbegin();
    refuse(tr("That stage message is no longer in the list."));
    return -1;
}

std::optional<QString> StageMessages::usableText(const QString &text)
{
    const std::optional<QString> usable = stageMessageText(text);
    if (!usable)
        refuse(tr("A stage message needs text, up to %1 characters.").arg(kMaxStageMessageLength));
    return usable;
}

bool StageMessages::commit(const StageMessageList &next)
{
    // Every edit starts with refresh() or find(), so the library is open.
    if (const Library::WriteNow w = saveStageMessages(*library(), m_saved, next); !w.ok()) {
        return refuse(w.busy() ? tr("Couldn't save the stage messages: the library is in use by another program. "
                                    "Try again.")
                               : tr("Couldn't save the stage messages: %1").arg(w.error));
    }
    setReport({});
    StageMessagesResult saved = m_saved;
    saved.messages = next;
    show(saved);
    return true;
}

bool StageMessages::add(const QString &text, int clearAfter)
{
    const std::optional<QString> usable = refresh() ? usableText(text) : std::nullopt;
    if (!usable)
        return false;
    StageMessageList next = messages();
    next << StageMessage{QUuid::createUuid(), *usable, std::clamp(clearAfter, 0, kMaxStageMessageSeconds), {}};
    return commit(next);
}

bool StageMessages::edit(const QString &id, const QString &text, int clearAfter)
{
    const qsizetype row = find(id);
    const std::optional<QString> usable = row < 0 ? std::nullopt : usableText(text);
    if (!usable)
        return false;
    StageMessageList next = messages();
    const bool newClearTime = next[row].edit(*usable, std::clamp(clearAfter, 0, kMaxStageMessageSeconds));
    if (!commit(next))
        return false;
    emit messageEdited(next[row], newClearTime);
    return true;
}

bool StageMessages::move(const QString &id, int by)
{
    const qsizetype from = find(id);
    if (from < 0)
        return false;
    const qsizetype to = from + (by < 0 ? -1 : 1);
    if (by == 0 || to < 0 || to >= messages().size())
        return true;
    StageMessageList next = messages();
    next.move(from, to);
    return commit(next);
}

bool StageMessages::remove(const QString &id)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    StageMessageList next = messages();
    next.removeAt(row);
    return commit(next);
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
