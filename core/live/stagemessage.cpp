#include "live/stagemessage.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace visualis {

std::optional<QString> stageMessageText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > kMaxStageMessageLength)
        return std::nullopt;
    return trimmed;
}

QString stageMessagesToJson(const StageMessageList &list)
{
    QJsonArray array;
    for (const StageMessage &m : list)
        array.append(QJsonObject{{"id", m.id.toString(QUuid::WithoutBraces)}, {"text", m.text},
                                 {"clearAfter", m.clearAfter}});
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

StageMessagesResult stageMessagesFromJson(const QString &json)
{
    StageMessagesResult result;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray()) {
        result.error = QStringLiteral("The stage messages couldn't be read.");
        return result;
    }
    QSet<QUuid> seen;
    int n = 0;
    for (const QJsonValue &v : doc.array()) {
        ++n;
        const QJsonObject o = v.toObject();
        const QUuid id = QUuid::fromString(o.value("id").toString());
        const std::optional<QString> text = stageMessageText(o.value("text").toString());
        if (id.isNull() || !text || seen.contains(id)) {
            result.warnings << QStringLiteral("Skipped stage message %1: %2.")
                                   .arg(n)
                                   .arg(id.isNull() ? QStringLiteral("it has no id")
                                        : !text     ? QStringLiteral("its text is empty or too long")
                                                    : QStringLiteral("its id is used twice"));
            continue;
        }
        seen.insert(id);
        const QJsonValue time = o.value("clearAfter");
        int clearAfter = time.toInt(-1);
        if (clearAfter < 0 || clearAfter > kMaxStageMessageSeconds) {
            if (!time.isUndefined())
                result.warnings << QStringLiteral("Stage message \"%1\": dropped its clear time.").arg(*text);
            clearAfter = 0;
        }
        result.messages << StageMessage{id, *text, clearAfter};
    }
    return result;
}

} // namespace visualis
