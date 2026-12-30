#include "live/rendereditem.h"

#include "pco/itemmedia.h"
#include "song/songlimits.h"
#include "template/overrides.h"

#include <algorithm>

namespace visualis {

namespace {

// Whether slide `s` shows words of its own. These are its lyrics or its text for a fixed-text region (#504). The
// template's fixed text and the credit line are the same on a slide without words, so they don't count.
bool showsOwnWords(const LiveItem &live, const LiveSlide &s)
{
    if (!s.slide.isBlank())
        return true;
    const Group *group = live.song.group(s.slide.groupId);
    if (!group)
        return false;
    const QMap<QString, QString> own = overrides::regionTexts(slideOverrideAsShown(group->slideOverride(s.slide.indexInGroup)));
    const Template &t = live.templateOf(s);
    return std::any_of(own.keyValueBegin(), own.keyValueEnd(), [&t](const auto &text) {
        const TextRegion *region = t.region(text.first);
        return region && overrides::takesSlideText(*region) && !text.second.trimmed().isEmpty();
    });
}

} // namespace

bool hasNoLyrics(const LiveItem &live)
{
    if (!live.source || live.source->kind != ServiceItem::Kind::Song || live.notInLibrary || !live.error.isEmpty())
        return false;
    return std::ranges::none_of(live.slides, [&live](const LiveSlide &s) {
        const bool ownBackground = s.background && s.background->source <= SlideBackground::Source::Song;
        return ownBackground || showsOwnWords(live, s);
    });
}

QString whyIncomplete(const RenderedItem &item)
{
    const QString notInLibrary = QStringLiteral("it isn't in the library");
    switch (item.item().kind) {
    case ServiceItem::Kind::Song:
        if (hasNoLyrics(item.live))
            return QStringLiteral("it has no lyrics");
        [[fallthrough]];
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
