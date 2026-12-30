#pragma once

#include "service/service.h"

namespace visualis {

// Giving a service item a file from the media library, and taking it back (#622). The item menu, a drop on
// the item and ServiceList all use these rules.

// Whether the item can show a file the operator chooses. A media item can, with or without a file, and so
// can a plain plan item such as "Welcome". A song that's waiting for lyrics can't, and neither can what's
// left of a song or presentation deleted from the library.
bool canTakeMedia(const ServiceItem &item);
// Makes it a media item that shows `asset`. Everything else about the item stays.
void setItemMedia(ServiceItem &item, const QUuid &asset);

// Whether the file can be taken back. Only an imported item can go back to what the plan made it. A media
// item that the operator added is nothing without its file, so they remove it instead.
bool canClearMedia(const ServiceItem &item);
// Has the item show what the plan made it show. "Welcome" is a plain item again, not an empty media item.
void clearItemMedia(ServiceItem &item);

} // namespace visualis
