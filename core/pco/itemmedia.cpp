#include "pco/itemmedia.h"

#include "pco/itemlink.h"
#include "pco/planimport.h"
#include "service/servicestore.h"
#include "song/songmatch.h"

namespace visualis {

MissingPart missingPart(const ServiceItem &item)
{
    if (item.kind == ServiceItem::Kind::Media && item.ref.isNull())
        return MissingPart::File;
    // Planning Center can mark an item as a song but have no song details for it.
    if (item.kind == ServiceItem::Kind::Placeholder
        && (snapshotSong(item.importSnapshot)
            || item.importSnapshot.value(QStringLiteral("itemType")).toString() == QLatin1String("song")))
        return MissingPart::Song;
    return MissingPart::None;
}

bool canTakeMedia(const ServiceItem &item)
{
    if (item.kind == ServiceItem::Kind::Media)
        return true;
    return item.kind == ServiceItem::Kind::Placeholder && !lostFromLibrary(item) && missingPart(item) != MissingPart::Song;
}

void setItemMedia(ServiceItem &item, const QUuid &asset)
{
    item.kind = ServiceItem::Kind::Media;
    item.ref = asset;
    item.arrangement = QUuid();
}

bool canClearMedia(const ServiceItem &item)
{
    return item.kind == ServiceItem::Kind::Media && !item.ref.isNull() && hasImportBase(item);
}

void clearItemMedia(ServiceItem &item)
{
    // Only what the item shows. A re-import keeps the other fields up to date while the item has a file.
    takeLink(item, importedItem(item.pcoItemId, item.importSnapshot));
}

} // namespace visualis
