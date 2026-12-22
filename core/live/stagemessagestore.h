#pragma once

#include "library/library.h"
#include "live/savedliststore.h"
#include "live/stagemessage.h"

namespace visualis {

// The library's saved list of stage messages (#373), through savedliststore.h.
StageMessagesResult loadStageMessages(const Library &library);
Library::WriteNow saveStageMessages(Library &library, const StageMessagesResult &loaded, const StageMessageList &messages);
using AddedStageMessages = AddedToSavedList;
AddedStageMessages addStageMessages(Library &library, const StageMessageList &messages);

} // namespace visualis
