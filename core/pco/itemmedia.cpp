#include "pco/itemmedia.h"

#include "pco/planimport.h"
#include "service/servicestore.h"
#include "song/songmatch.h"

namespace visualis {

namespace {

// Whether the plan says that the item is a song, even one that Planning Center has no song details for.
bool plannedAsSong(const ServiceItem &item)
{
    return snapshotSong(item.importSnapshot)
           || item.importSnapshot.value(QStringLiteral("itemType")).toString() == QLatin1String("song");
}

} // namespace

bool canTakeMedia(const ServiceItem &item)
{
    if (item.kind == ServiceItem::Kind::Media)
        return true;
    return item.kind == ServiceItem::Kind::Placeholder && !lostFromLibrary(item) && !plannedAsSong(item);
}

void setItemMedia(ServiceItem &item, const QUuid &asset)
{
    item.kind = ServiceItem::Kind::Media;
    item.ref = asset;
    item.arrangement = QUuid();
}

bool canClearMedia(const ServiceItem &item)
{
    return item.kind == ServiceItem::Kind::Media && !item.ref.isNull() && knownBase(item);
}

void clearItemMedia(ServiceItem &item)
{
    // Only what the item shows. A re-import keeps the other fields up to date while the item has a file.
    const ServiceItem planned = importedItem(item.pcoItemId, item.importSnapshot);
    item.kind = planned.kind;
    item.ref = planned.ref;
    item.arrangement = planned.arrangement;
}

} // namespace visualis
