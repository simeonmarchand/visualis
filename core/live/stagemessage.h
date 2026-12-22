#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <optional>

namespace visualis {

// One message in the library's saved list (#373), such as "Wrap up". The operator shows it on the
// stage from the right rail. In the text, "{clock}" stands for the time (ClockFormat::fillIn).
struct StageMessage {
    QUuid id;
    QString text;
    int clearAfter = 0;   // seconds until it clears itself, or 0 to stay until the operator clears it

    bool operator==(const StageMessage &) const = default;
};

using StageMessageList = QList<StageMessage>;

// The message on the stage now.
struct LiveStageMessage {
    StageMessage message;
    QDateTime clearsAt;   // UTC, or invalid when it doesn't clear itself

    bool isNull() const { return message.text.isEmpty(); }
    bool operator==(const LiveStageMessage &) const = default;
};

// The library setting that holds the list.
inline const QString kStageMessagesSetting = QStringLiteral("stage_messages");
inline constexpr int kMaxStageMessageLength = 500;
inline constexpr int kMaxStageMessageSeconds = 24 * 60 * 60;

// The text as stored: trimmed. Nothing when it's empty or over kMaxStageMessageLength.
std::optional<QString> stageMessageText(const QString &text);

// As stored in the library's settings and in a library export: [{"id", "text", "clearAfter"}, ...].
QString stageMessagesToJson(const StageMessageList &list);
struct StageMessagesResult {
    StageMessageList messages;
    // Entries that were skipped or changed. An entry with no usable id or text, or with an earlier
    // entry's id, is skipped. A bad time becomes 0.
    QStringList warnings;
    QString error;   // set when the text isn't a JSON array; `messages` is then empty
};
StageMessagesResult stageMessagesFromJson(const QString &json);

} // namespace visualis
