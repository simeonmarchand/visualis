#pragma once

#include "live/savedlist.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

// One message in the library's saved list (#373), such as "Wrap up". The operator shows it on the
// stage from the right rail. In the text, "{clock}" stands for the time and
// "{timer}" for the stage timer (fillInStageMessage).
struct StageMessage {
    QUuid id;
    QString text;
    int clearAfter = 0;   // seconds until it clears itself, or 0 to stay until the operator clears it
    // What this version doesn't use from the stored entry, so saving the list keeps it: fields it
    // doesn't know, and a "clearAfter" it can't use.
    QJsonObject extra;

    // Changes the text and clear time, and returns whether the clear time changed. A stored clear
    // time this version can't use reads as 0, and stays stored until it's set to something else.
    bool edit(const QString &newText, int newClearAfter);

    bool operator==(const StageMessage &) const = default;
};

using StageMessageList = QList<StageMessage>;

// The message that's up.
struct LiveStageMessage {
    StageMessage message;
    QDateTime clearsAt;   // UTC, or invalid when it doesn't clear itself

    bool isNull() const { return message.text.isEmpty(); }
    // Whether the message should have cleared itself by `now`.
    bool hasRunOut(const QDateTime &now) const
    {
        return message.clearAfter > 0 && clearsAt.isValid() && clearsAt <= now;
    }
    bool operator==(const LiveStageMessage &) const = default;
};

// The library setting that holds the list.
inline const QString kStageMessagesSetting = QStringLiteral("stage_messages");
inline constexpr int kMaxStageMessageLength = 500;
inline constexpr int kMaxStageMessageSeconds = 24 * 60 * 60;

// The text as stored, which is trimmed. Returns nothing when the text is empty or longer than
// kMaxStageMessageLength.
std::optional<QString> stageMessageText(const QString &text);

// The message's text as the stage shows it. Each "{clock}", in either case, becomes `clock`, the time
// in the box's format. Each "{timer}" becomes `timer`, the stage timer's text (#372), or "--:--" when
// `timer` is empty.
QString fillInStageMessage(const QString &text, const QString &clock, const QString &timer);
// Whether the text has a "{timer}". A Message box that shows such a text shows the stage timer too.
bool showsStageTimer(const QString &text);

// One message as {"id", "text", "clearAfter"} plus its `extra`. The crash journal uses this format too.
QJsonObject stageMessageToJson(const StageMessage &message);
// Returns nothing when the message has no usable id or text. A bad time reads as 0. `problem`
// says what was wrong.
std::optional<StageMessage> stageMessageFromJson(const QJsonValue &json, QString *problem);

// The saved list of stage messages, for savedlist.h and savedliststore.h.
const SavedListKind<StageMessage> &savedStageMessages();

} // namespace visualis
