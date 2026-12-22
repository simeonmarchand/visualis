#include "live/stagemessagestore.h"

#include <algorithm>

namespace visualis {

StageMessagesResult loadStageMessages(const Library &library)
{
    const Library::SettingRead stored = library.readSetting(kStageMessagesSetting);
    if (!stored.error.isEmpty())
        return {{}, {}, {}, QStringLiteral("The saved stage messages couldn't be read: %1").arg(stored.error)};
    return stored.value.isEmpty() ? StageMessagesResult{} : stageMessagesFromJson(stored.value);
}

Library::WriteNow saveStageMessages(Library &library, const StageMessagesResult &loaded, const StageMessageList &messages)
{
    if (!loaded.error.isEmpty())
        return {Library::WriteNow::Outcome::Failed,
                QStringLiteral("the saved list couldn't be read, so it was left as it is")};
    return library.setSetting(kStageMessagesSetting, stageMessagesToJson(messages, loaded.skipped));
}

AddedStageMessages addStageMessages(Library &library, const StageMessageList &messages)
{
    const StageMessagesResult own = loadStageMessages(library);
    AddedStageMessages result;
    StageMessageList all = own.messages;
    for (const StageMessage &m : messages) {
        if (std::any_of(own.messages.cbegin(), own.messages.cend(), [&m](const StageMessage &o) { return o.id == m.id; }))
            ++result.alreadyThere;
        else
            all << m;
    }
    if (all.size() == own.messages.size())
        return result;
    if (const Library::WriteNow w = saveStageMessages(library, own, all); !w.ok())
        result.error = w.busy() ? QStringLiteral("the library is in use by another program") : w.error;
    else
        result.added = int(all.size() - own.messages.size());
    return result;
}

} // namespace visualis
