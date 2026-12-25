#include "print/printsheet.h"

#include "live/itemtiming.h"
#include "media/mediafiles.h"
#include "scripture/reference.h"
#include "service/servicetotals.h"
#include "song/songlimits.h"
#include "template/overrides.h"

#include <QSet>

#include <algorithm>

namespace visualis {

namespace {

const QString kSeparator = QStringLiteral(" · ");

const QString kUnlabelled = QStringLiteral("Slides");   // as in Edit's strip

// The groups' labels, one for each step that plays. A step without a label reads "Slides", unless no
// step has one: the list is then empty.
QStringList playedLabels(const QList<LiveSlide> &slides)
{
    QStringList labels;
    bool labelled = false;
    int step = -1;
    for (const LiveSlide &s : slides) {
        if (s.slide.step == step)
            continue;
        step = s.slide.step;
        const QString label = s.slide.groupLabel.simplified();
        labelled = labelled || !label.isEmpty();
        labels << (label.isEmpty() ? kUnlabelled : label);
    }
    return labelled ? labels : QStringList();
}

QString playedOrder(const QList<LiveSlide> &slides)
{
    return playedLabels(slides).join(QStringLiteral(", "));
}

QString songDetail(const LiveItem &live)
{
    QStringList parts{playedOrder(live.slides)};
    if (const QString key = live.source->importSnapshot.value(QStringLiteral("key")).toString().simplified(); !key.isEmpty())
        parts << QStringLiteral("Key: ") + key;
    parts.removeAll(QString());
    return parts.join(kSeparator);
}

// The first translation that shows, whose verses and attribution are printed.
QString printedTranslation(const ScriptureExpansion &reading)
{
    const auto shows = std::ranges::find_if(reading.translations, [](const QString &t) { return !t.isEmpty(); });
    return shows == reading.translations.cend() ? QString() : *shows;
}

QString readingDetail(const RenderedItem &item)
{
    const QString title = item.live.source->title, reference = readingReference(*item.live.source);
    const std::optional<ScriptureMention> mention = findScriptureReference(title);
    const bool inTitle = title.trimmed() == reference.trimmed() || sameVerses(title, reference)
                         || (mention && sameVerses(mention->reference, reference));
    QStringList parts{inTitle ? QString() : shownReference(reference), printedTranslation(item.reading)};
    parts.removeAll(QString());
    return parts.join(kSeparator);
}

QString itemDetail(const RenderedItem &item, const MediaSnapshot &media)
{
    switch (item.live.source->kind) {
    case ServiceItem::Kind::Song:
        return songDetail(item.live);
    case ServiceItem::Kind::Scripture:
        return readingDetail(item);
    case ServiceItem::Kind::Presentation: {
        const qsizetype slides = item.live.slides.size();
        return slides == 0   ? QString()
               : slides == 1 ? QStringLiteral("1 slide")
                             : QStringLiteral("%1 slides").arg(slides);
    }
    case ServiceItem::Kind::Media: {
        const qint64 length = runningTime(*item.live.source, media).value_or(0);
        return length > 0 ? durationText(length) : QString();
    }
    case ServiceItem::Kind::Header:
    case ServiceItem::Kind::Text:
    case ServiceItem::Kind::Placeholder:
        break;
    }
    return {};
}

// `text` with '\n' for every kind of line break, and no blank lines around it.
QString plainLines(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(u'\r', u'\n').replace(QChar(QChar::LineSeparator), u'\n').replace(QChar(QChar::ParagraphSeparator), u'\n');
    QStringList lines = text.split(u'\n');
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
        lines.removeLast();
    while (!lines.isEmpty() && lines.first().trimmed().isEmpty())
        lines.removeFirst();
    return lines.join(u'\n');
}

void addSlideText(PrintBlock &block, const QString &slideText)
{
    const QString text = plainLines(slideText);
    if (!text.isEmpty())
        block.text += (block.text.isEmpty() ? QString() : QStringLiteral("\n")) + text;
}

// Each group once, where it is first played. A group without words isn't listed.
QList<PrintBlock> playedBlocks(const QList<LiveSlide> &slides)
{
    const bool labelled = !playedLabels(slides).isEmpty();
    QList<PrintBlock> blocks;
    QSet<QUuid> printed;
    int step = -1;
    bool repeat = false;
    for (const LiveSlide &s : slides) {
        if (s.slide.step != step) {
            step = s.slide.step;
            repeat = printed.contains(s.slide.groupId);
            printed.insert(s.slide.groupId);
            if (!repeat) {
                const QString label = s.slide.groupLabel.simplified();
                blocks << PrintBlock{label.isEmpty() && labelled ? kUnlabelled : label, {}};
            }
        }
        if (!repeat)
            addSlideText(blocks.last(), s.slide.text);
    }
    blocks.removeIf([](const PrintBlock &b) { return b.text.isEmpty(); });
    return blocks;
}

// The groups of a library song that `slides` doesn't play, in display order.
QList<PrintBlock> blocksNotPlayed(const LiveItem &live)
{
    QSet<QUuid> played;
    for (const LiveSlide &s : live.slides)
        played.insert(s.slide.groupId);
    QList<PrintBlock> blocks;
    for (const Group &group : live.song.groups) {
        if (played.contains(group.id))
            continue;
        const QString label = group.label.simplified();
        PrintBlock block{label.isEmpty() ? kUnlabelled : label, {}};
        for (qsizetype i = 0; i < group.slides.size(); ++i) {
            const QJsonObject slide = group.slideOverride(i);
            // liveItem ignores overrides over the limit, so that slide isn't disabled.
            if (slideOverrideTooLarge(slide) || overrides::slideEnabled(slide))
                addSlideText(block, group.slides[i]);
        }
        if (!block.text.isEmpty())
            blocks << block;
    }
    return blocks;
}

PrintWords songWords(const LiveItem &live)
{
    PrintWords words;
    if (const QString order = playedOrder(live.slides); !order.isEmpty())
        words.detail = QStringLiteral("Order: ") + order;
    words.blocks = playedBlocks(live.slides);
    words.credits = creditLine(live.song.title, live.song.credits, live.ccliLicense).split(u'\n', Qt::SkipEmptyParts);
    return words;
}

// Each verse whole, though a slide may cut it.
QList<PrintBlock> verseBlocks(const QList<ReadingVerse> &verses)
{
    QList<PrintBlock> blocks;
    for (const ReadingVerse &v : verses) {
        const QString text = v.text.simplified();
        if (v.continued && !blocks.isEmpty())
            blocks.last().text += u' ' + text;
        else
            blocks << PrintBlock{{}, v.number.isEmpty() ? text : (v.number + u' ' + text).trimmed()};
    }
    return blocks;
}

// The words of a song, reading or text item. The other kinds have none.
PrintWords itemWords(const RenderedItem &item)
{
    PrintWords words;
    switch (item.live.source->kind) {
    case ServiceItem::Kind::Song:
        words = songWords(item.live);
        break;
    case ServiceItem::Kind::Scripture:
        words.detail = readingDetail(item);
        words.blocks = verseBlocks(item.reading.verses);
        // Some translations' attribution is only the abbreviation, which `detail` already has.
        if (item.reading.attribution.trimmed() != printedTranslation(item.reading))
            words.credits = item.reading.attribution.split(u'\n', Qt::SkipEmptyParts);
        break;
    case ServiceItem::Kind::Text:
        words.blocks = playedBlocks(item.live.slides);
        break;
    case ServiceItem::Kind::Header:
    case ServiceItem::Kind::Presentation:
    case ServiceItem::Kind::Media:
    case ServiceItem::Kind::Placeholder:
        break;
    }
    words.title = item.live.source->title;
    return words;
}

} // namespace

PrintSheet servicePrintSheet(const Service &service, const QList<RenderedItem> &items, const MediaSnapshot &media,
                             bool withWords)
{
    PrintSheet sheet;
    sheet.title = service.title;
    if (service.date.isValid())
        sheet.subtitle = service.date.toString(QStringLiteral("dddd, d MMMM yyyy"));
    int number = 0;
    qint64 total = 0;
    for (const RenderedItem &item : items) {
        const ServiceItem &source = *item.live.source;
        if (source.kind == ServiceItem::Kind::Header) {
            sheet.rows << PrintRow{.heading = true, .title = source.title};
            continue;
        }
        const int planned = plannedSeconds(source);
        total += planned;
        sheet.rows << PrintRow{.number = ++number,
                               .title = source.title,
                               .detail = itemDetail(item, media),
                               .length = planned > 0 ? durationText(planned * 1000LL) : QString()};
        if (!withWords)
            continue;
        if (const PrintWords words = itemWords(item); !words.blocks.isEmpty())
            sheet.words << words;
    }
    if (total > 0)
        sheet.total = durationText(total * 1000);
    return sheet;
}

PrintSheet songPrintSheet(const LiveItem &song)
{
    PrintWords words = songWords(song);
    words.notPlayed = blocksNotPlayed(song);
    return PrintSheet{.title = song.song.title, .words = {words}};
}

} // namespace visualis
