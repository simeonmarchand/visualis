#include "live/stagemessage.h"

#include <QJsonDocument>
#include <QSet>

namespace visualis {

std::optional<QString> stageMessageText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > kMaxStageMessageLength)
        return std::nullopt;
    return trimmed;
}

bool StageMessage::edit(const QString &newText, int newClearAfter)
{
    text = newText;
    if (newClearAfter == clearAfter)
        return false;
    clearAfter = newClearAfter;
    extra.remove("clearAfter");
    return true;
}

QJsonObject stageMessageToJson(const StageMessage &message)
{
    QJsonObject o = message.extra;
    o["id"] = message.id.toString(QUuid::WithoutBraces);
    o["text"] = message.text;
    if (!o.contains("clearAfter"))
        o["clearAfter"] = message.clearAfter;
    return o;
}

std::optional<StageMessage> stageMessageFromJson(const QJsonValue &json, QString *problem)
{
    QJsonObject o = json.toObject();
    const QUuid id = QUuid::fromString(o.value("id").toString());
    const std::optional<QString> text = stageMessageText(o.value("text").toString());
    if (id.isNull() || !text) {
        *problem = id.isNull() ? QStringLiteral("it has no id") : QStringLiteral("its text is empty or too long");
        return std::nullopt;
    }
    int clearAfter = o.value("clearAfter").toInt(o.contains("clearAfter") ? -1 : 0);
    if (clearAfter < 0 || clearAfter > kMaxStageMessageSeconds) {
        *problem = QStringLiteral("its clear time can't be used, so it stays until it's cleared");
        clearAfter = 0;
    } else {
        o.remove("clearAfter");
    }
    o.remove("id");
    o.remove("text");
    return StageMessage{id, *text, clearAfter, o};
}

QString stageMessagesToJson(const StageMessageList &list, const QJsonArray &skipped)
{
    QJsonArray array;
    for (const StageMessage &m : list)
        array.append(stageMessageToJson(m));
    for (const QJsonValue &v : skipped)
        array.append(v);
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

StageMessagesResult stageMessagesFromJson(const QString &json)
{
    StageMessagesResult result;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray()) {
        result.error = QStringLiteral("The saved stage messages couldn't be read.");
        return result;
    }
    QSet<QUuid> seen;
    const QJsonArray entries = doc.array();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        QString problem;
        std::optional<StageMessage> m = stageMessageFromJson(entries[i], &problem);
        if (m && seen.contains(m->id)) {
            problem = QStringLiteral("its id is used twice");
            m.reset();
        }
        if (!problem.isEmpty())
            result.warnings << QStringLiteral("Stage message %1%2: %3.")
                                   .arg(QString::number(i + 1), m ? QString() : QStringLiteral(" was skipped"), problem);
        if (m) {
            seen.insert(m->id);
            result.messages << *m;
        } else {
            result.skipped.append(entries[i]);
        }
    }
    return result;
}

} // namespace visualis
