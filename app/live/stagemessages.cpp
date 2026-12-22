#include "live/stagemessages.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

StageMessages::StageMessages(SongLibrary *songs, QObject *parent)
    : SavedListModelOf(songs, savedStageMessages(), parent)
{
}

StageMessages *StageMessages::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageMessages(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

QVariant StageMessages::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= items().size())
        return {};
    const StageMessage &m = items()[index.row()];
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

std::optional<QString> StageMessages::usableText(const QString &text)
{
    const std::optional<QString> usable = stageMessageText(text);
    if (!usable)
        refuse(tr("A stage message needs text, up to %1 characters.").arg(kMaxStageMessageLength));
    return usable;
}

bool StageMessages::add(const QString &text, int clearAfter)
{
    const std::optional<QString> usable = refresh() ? usableText(text) : std::nullopt;
    if (!usable)
        return false;
    StageMessageList next = items();
    next << StageMessage{QUuid::createUuid(), *usable, std::clamp(clearAfter, 0, kMaxStageMessageSeconds), {}};
    return commit(next);
}

bool StageMessages::edit(const QString &id, const QString &text, int clearAfter)
{
    const qsizetype row = find(id);
    const std::optional<QString> usable = row < 0 ? std::nullopt : usableText(text);
    if (!usable)
        return false;
    StageMessageList next = items();
    const bool newClearTime = next[row].edit(*usable, std::clamp(clearAfter, 0, kMaxStageMessageSeconds));
    if (!commit(next))
        return false;
    emit messageEdited(next[row], newClearTime);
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
