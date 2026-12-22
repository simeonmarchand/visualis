#include "live/stagemessage.h"

#include <QRegularExpression>

namespace visualis {

std::optional<QString> stageMessageText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > kMaxStageMessageLength)
        return std::nullopt;
    return trimmed;
}

QString fillInStageMessage(const QString &text, const QString &clock, const QString &timer)
{
    static const QRegularExpression token(QStringLiteral("\\{(clock|timer)\\}"), QRegularExpression::CaseInsensitiveOption);
    // This makes one pass, so it never fills in text that it already filled in.
    QString out;
    qsizetype from = 0;
    for (const QRegularExpressionMatch &m : token.globalMatch(text)) {
        out += QStringView(text).sliced(from, m.capturedStart() - from);
        if (m.capturedView(1).compare(u"clock", Qt::CaseInsensitive) == 0)
            out += clock;
        else
            out += timer.isEmpty() ? QStringLiteral("--:--") : timer;
        from = m.capturedEnd();
    }
    return out + QStringView(text).sliced(from);
}

bool showsStageTimer(const QString &text)
{
    return text.contains(QStringLiteral("{timer}"), Qt::CaseInsensitive);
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

const SavedListKind<StageMessage> &savedStageMessages()
{
    static const SavedListKind<StageMessage> kind{{QStringLiteral("stage message"), QStringLiteral("stage messages"),
                                                   stageMessageToJson, stageMessageFromJson},
                                                  kStageMessagesSetting};
    return kind;
}

} // namespace visualis
