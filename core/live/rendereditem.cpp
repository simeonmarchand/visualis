#include "live/rendereditem.h"

#include "pco/itemmedia.h"

namespace visualis {

QString whyIncomplete(const RenderedItem &item)
{
    const QString notInLibrary = QStringLiteral("it isn't in the library");
    switch (item.item().kind) {
    case ServiceItem::Kind::Song:
    case ServiceItem::Kind::Presentation:
        return item.live.notInLibrary ? notInLibrary : item.live.error;
    case ServiceItem::Kind::Text:
        return item.live.error;
    case ServiceItem::Kind::Scripture:
        return (item.expansion.song ? item.expansion.leftOut : item.expansion.warnings).join(u' ');
    case ServiceItem::Kind::Placeholder:
        // This is a song from the plan that isn't linked, or what remains of a deleted song. A deleted
        // presentation leaves the same kind of item.
        return item.live.notInLibrary || missingPart(item.item()) == MissingPart::Song ? notInLibrary : QString();
    case ServiceItem::Kind::Media:
        return missingPart(item.item()) == MissingPart::File ? QStringLiteral("it has no file yet") : QString();
    case ServiceItem::Kind::Header:
        break;
    }
    return {};
}

} // namespace visualis
