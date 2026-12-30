#pragma once

#include "service/service.h"

namespace visualis {

// The rules for giving a service item a file from the media library, and for clearing it (#622). The item
// menu, a drop on the item and ServiceList all use them.

// Whether the item can show a file that the operator chooses. A media item can, with or without a file. A plain
// plan item such as "Welcome" can too. A song that's waiting for lyrics can't. Neither can what's left of a song
// or presentation that was added by hand and then deleted from the library.
bool canTakeMedia(const ServiceItem &item);
// Makes the item a media item that shows `asset`. Everything else about the item stays the same.
void setItemMedia(ServiceItem &item, const QUuid &asset);

// Whether the file can be cleared. Only an imported item can go back to what the plan made it. A media item that
// the operator added has nothing to show without its file, so the operator removes the item instead.
bool canClearMedia(const ServiceItem &item);
// Makes the item show what the plan made it show. "Welcome" becomes a plain item again, not an empty media item.
void clearItemMedia(ServiceItem &item);

} // namespace visualis
