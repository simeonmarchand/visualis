#include "live/rendereditem.h"

#include "pco/itemmedia.h"

#include <algorithm>

namespace visualis {

bool hasNoLyrics(const LiveItem &live)
{
    if (!live.source || live.source->kind != ServiceItem::Kind::Song || live.notInLibrary || !live.error.isEmpty())
        return false;
    return std::ranges::none_of(live.slides, [&live](const LiveSlide &s) {
        return !s.slide.isBlank() || (s.background && s.background->fromSlideOrGroup())
               || std::ranges::any_of(ownBoxTexts(live, s), [](const QString &text) { return !text.trimmed().isEmpty(); });
    });
}

QString whyIncomplete(const RenderedItem &item)
{
    const QString notInLibrary = QStringLiteral("it isn't in the library");
    switch (item.item().kind) {
    case ServiceItem::Kind::Song:
    case ServiceItem::Kind::Presentation:
        if (item.live.notInLibrary)
            return notInLibrary;
        return hasNoLyrics(item.live) ? QStringLiteral("it has no lyrics to show") : item.live.error;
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
