#pragma once

#include "library/library.h"
#include "live/stagemessage.h"

namespace visualis {

// The library's saved list of stage messages (#373), stored as one library setting. The app's list,
// the export and the import all read and write it here, so they treat a damaged list alike.

// Returns an empty list when nothing is saved, and an error when the read fails.
StageMessagesResult loadStageMessages(const Library &library);

// Replaces the messages in `loaded` with `messages` and saves them, along with the entries that
// couldn't be read. Doesn't wait on another program's lock. Returns an error when `loaded` couldn't
// be read at all, so a damaged list is never overwritten.
Library::WriteNow saveStageMessages(Library &library, const StageMessagesResult &loaded, const StageMessageList &messages);

struct AddedStageMessages {
    int added = 0;
    int alreadyThere = 0;   // the library has their ids, and its own are left as they are
    QString error;          // nothing was added
};
// Adds the messages the library lacks after its own.
AddedStageMessages addStageMessages(Library &library, const StageMessageList &messages);

} // namespace visualis
