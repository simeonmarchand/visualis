#include "live/stagemessagestore.h"

namespace visualis {

StageMessagesResult loadStageMessages(const Library &library)
{
    const SavedList<StageMessage> read = loadSavedList(library, savedStageMessages());
    return {read.items, read.skipped, read.warnings, read.error};
}

Library::WriteNow saveStageMessages(Library &library, const StageMessagesResult &loaded, const StageMessageList &messages)
{
    return saveSavedList(library, savedStageMessages(), {loaded.messages, loaded.skipped, loaded.warnings, loaded.error},
                         messages);
}

AddedStageMessages addStageMessages(Library &library, const StageMessageList &messages)
{
    return addToSavedList(library, savedStageMessages(), messages);
}

} // namespace visualis
