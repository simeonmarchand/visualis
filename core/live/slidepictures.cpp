#include "live/slidepictures.h"

#include "library/libraryfiles.h"
#include "song/songlimits.h"

#include <algorithm>

namespace visualis {

namespace {

// Names an item in the report, such as "3. Joy" in a service.
QString itemName(int itemNumber, const QString &title)
{
    return itemNumber > 0 ? QStringLiteral("%1. %2").arg(QString::number(itemNumber), title) : title;
}

// Adds a picture for each of the item's slides, without a file name.
void addPictures(SlidePictures &out, const LiveItem &live, const QString &title, int itemNumber,
                 const BackgroundRef &serviceDefault)
{
    const bool deck = live.source && live.source->kind == ServiceItem::Kind::Presentation;
    int number = 0;
    for (const LiveSlide &s : live.slides) {
        const std::optional<SlideBackground> background = backgroundOrDefault(s, serviceDefault, {});
        out.pictures << SlidePicture{.itemTitle = title,
                                     .groupLabel = s.slide.groupLabel,
                                     .itemNumber = itemNumber,
                                     .slideNumber = ++number,
                                     .content = s.previewContent(),
                                     .background = background ? background->background : BackgroundRef()};
        if (deck && s.slide.image.isEmpty())
            out.problems << QStringLiteral("%1: its picture is missing").arg(out.pictures.last().name());
    }
    if (live.slides.isEmpty())
        return;
    for (const Template &t : live.templatesUsed())
        out.uses << t.id;
}

QString padded(int number, int digits)
{
    return QStringLiteral("%1").arg(number, digits, 10, QLatin1Char('0'));
}

// Names the files, after every picture is there, because the largest number sets how many digits each has.
void nameFiles(SlidePictures &out)
{
    int largestItem = 0, largestSlide = 0;
    for (const SlidePicture &p : std::as_const(out.pictures)) {
        largestItem = std::max(largestItem, p.itemNumber);
        largestSlide = std::max(largestSlide, p.slideNumber);
    }
    const int itemDigits = int(QString::number(largestItem).size()), slideDigits = int(QString::number(largestSlide).size());
    for (SlidePicture &p : out.pictures) {
        // A media item's, a reading's or a deck's group can have the item's title as its label.
        const bool hasLabel = !p.groupLabel.trimmed().isEmpty() && p.groupLabel != p.itemTitle;
        QString name = padded(p.slideNumber, slideDigits) + u' ';
        if (p.itemNumber > 0)
            name = padded(p.itemNumber, itemDigits) + u'-' + name + p.itemTitle
                   + (hasLabel ? QStringLiteral(" - ") + p.groupLabel : QString());
        else
            name += hasLabel ? p.groupLabel : p.itemTitle;
        p.fileName = fileNameStem(name) + QStringLiteral(".png");
    }
}

// Why the item gives no pictures though it should, or "".
QString whyMissing(const RenderedItem &item)
{
    if (!item.live.error.isEmpty())
        return item.live.error;
    if (item.live.notInLibrary)
        return QStringLiteral("it isn't in the library");
    if (item.item().kind == ServiceItem::Kind::Scripture && !item.expansion.song)
        return item.expansion.warnings.join(u' ');
    return {};
}

} // namespace

QString SlidePicture::name() const
{
    return QStringLiteral("%1, slide %2").arg(itemName(itemNumber, itemTitle), QString::number(slideNumber));
}

SlidePictures servicePictures(const Service &service, const QList<RenderedItem> &items)
{
    SlidePictures out{.title = service.title};
    int number = 0;
    for (const RenderedItem &item : items) {
        const ServiceItem &source = item.item();
        if (source.kind == ServiceItem::Kind::Header)
            continue;
        ++number;
        if (const QString why = whyMissing(item); !why.isEmpty())
            out.problems << QStringLiteral("%1: %2").arg(itemName(number, source.title), why);
        if (source.kind == ServiceItem::Kind::Song)
            out.uses << source.ref;
        addPictures(out, item.live, source.title, number, service.defaultBackground);
    }
    nameFiles(out);
    return out;
}

SlidePictures songPictures(const Song &song, const TemplateSet &templates, const QString &ccliLicense)
{
    SlidePictures out{.title = song.title, .uses = {song.id}};
    if (const QString error = songLimitError(song); !error.isEmpty()) {
        out.problems << QStringLiteral("%1: %2").arg(song.title, error);
        return out;
    }
    // An arrangement without the repeats, so the credit goes on the first and last of these slides.
    Song once = song;
    Arrangement order{QUuid::createUuid(), {}, {}, {}};
    QSet<QUuid> seen;
    for (const QUuid &group : song.playOrder()) {
        if (!seen.contains(group))
            order.sequence << group;
        seen.insert(group);
    }
    once.arrangements = {order};
    addPictures(out, liveSong(once, order.id, templates, ccliLicense), song.title, 0, {});
    nameFiles(out);
    return out;
}

SlidePictures itemPictures(const LiveItem &live)
{
    SlidePictures out{.title = live.song.title};
    if (!live.error.isEmpty())
        out.problems << QStringLiteral("%1: %2").arg(live.song.title, live.error);
    addPictures(out, live, live.song.title, 0, {});
    nameFiles(out);
    return out;
}

} // namespace visualis
