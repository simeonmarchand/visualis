#include "print/printsheet.h"

#include "live/itemtiming.h"
#include "media/mediafiles.h"
#include "scripture/reference.h"
#include "service/servicetotals.h"

#include <QSet>

#include <algorithm>

namespace visualis {

namespace {

const QString kSeparator = QStringLiteral(" · ");

const QString kUnlabelled = QStringLiteral("Slides");   // as in Edit's strip

// Returns `text` with '\n' for every kind of line break, and without blank lines at its start or end.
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

// Adds a slide's words to the words of its group.
void addSlideText(QString &words, const QString &slideText)
{
    const QString text = plainLines(slideText);
    if (!text.isEmpty())
        words += (words.isEmpty() ? QString() : QStringLiteral("\n")) + text;
}

// A group at the step where it plays. Its label is empty only if no step has a label. Otherwise a group
// without a label reads "Slides".
struct PlayedStep {
    QUuid groupId;
    QString label;
    QString text;
};

QList<PlayedStep> playedSteps(const LiveItem &live)
{
    const QList<LiveSlide> &slides = live.slides;
    QList<PlayedStep> steps;
    for (qsizetype i = 0; i < slides.size(); ++i) {
        if (startsGroup(slides, i))
            steps << PlayedStep{slides[i].slide.groupId, slides[i].slide.groupLabel.simplified(), {}};
        addSlideText(steps.last().text, slides[i].slide.text);
        for (const QString &text : ownBoxTexts(live, slides[i]))
            addSlideText(steps.last().text, text);
    }
    if (std::ranges::any_of(steps, [](const PlayedStep &s) { return !s.label.isEmpty(); })) {
        for (PlayedStep &step : steps) {
            if (step.label.isEmpty())
                step.label = kUnlabelled;
        }
    }
    return steps;
}

// Returns the order as text, such as "Verse 1, Chorus, Verse 2, Chorus", or "" when no step has a label.
QString orderText(const QList<PlayedStep> &steps)
{
    QStringList labels;
    for (const PlayedStep &step : steps)
        labels << step.label;
    labels.removeAll(QString());
    return labels.join(QStringLiteral(", "));
}

// Lists each group once, where it first plays. It leaves out a group without words.
QList<PrintBlock> blocksOf(const QList<PlayedStep> &steps)
{
    QList<PrintBlock> blocks;
    QSet<QUuid> printed;
    for (const PlayedStep &step : steps) {
        if (!step.text.isEmpty() && !printed.contains(step.groupId))
            blocks << PrintBlock{step.label, step.text};
        printed.insert(step.groupId);
    }
    return blocks;
}

QString songDetail(const LiveItem &live)
{
    QStringList parts{orderText(playedSteps(live))};
    if (const QString key = live.source->importSnapshot.value(QStringLiteral("key")).toString().simplified(); !key.isEmpty())
        parts << QStringLiteral("Key: ") + key;
    parts.removeAll(QString());
    return parts.join(kSeparator);
}

// Returns the first translation that shows. The sheet prints its verses and attribution.
QString printedTranslation(const ScriptureExpansion &expansion)
{
    const auto shows = std::ranges::find_if(expansion.translations, [](const QString &t) { return !t.isEmpty(); });
    return shows == expansion.translations.cend() ? QString() : *shows;
}

QString readingDetail(const RenderedItem &item)
{
    const QString title = item.item().title, reference = readingReference(item.item());
    const std::optional<ScriptureMention> mention = findScriptureReference(title);
    const bool inTitle = title.trimmed() == reference.trimmed() || sameVerses(title, reference)
                         || (mention && sameVerses(mention->reference, reference));
    QStringList parts{inTitle ? QString() : shownReference(reference), printedTranslation(item.expansion)};
    parts.removeAll(QString());
    return parts.join(kSeparator);
}

QString itemDetail(const RenderedItem &item, const MediaSnapshot &media)
{
    switch (item.item().kind) {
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
        const qint64 length = runningTime(item.item(), media).value_or(0);
        return length > 0 ? durationText(length) : QString();
    }
    case ServiceItem::Kind::Header:
    case ServiceItem::Kind::Text:
    case ServiceItem::Kind::Placeholder:
        break;
    }
    return {};
}

// Returns the groups of a library song that `live` doesn't play, in display order. They are rendered as an
// arrangement of their own, so their words come from the same place as those that play.
QList<PrintBlock> blocksNotPlayed(const LiveItem &live, const TemplateSet &templates)
{
    QSet<QUuid> played;
    for (const LiveSlide &s : live.slides)
        played.insert(s.slide.groupId);
    Arrangement rest{QUuid::createUuid(), {}, {}, {}};
    for (const Group &group : live.song.groups) {
        if (!played.contains(group.id))
            rest.sequence << group.id;
    }
    Song song = live.song;
    song.arrangements = {rest};
    QList<PrintBlock> blocks = blocksOf(playedSteps(liveSong(song, rest.id, templates, live.ccliLicense)));
    for (PrintBlock &block : blocks) {
        if (block.label.isEmpty())
            block.label = kUnlabelled;
    }
    return blocks;
}

PrintWords songWords(const LiveItem &live)
{
    const QList<PlayedStep> steps = playedSteps(live);
    PrintWords words;
    if (const QString order = orderText(steps); !order.isEmpty())
        words.detail = QStringLiteral("Order: ") + order;
    words.blocks = blocksOf(steps);
    words.credits = creditLine(live.song.title, live.song.credits, live.ccliLicense).split(u'\n', Qt::SkipEmptyParts);
    return words;
}

// API.Bible's terms (section 12) allow at most this many of its verses in one print (#208).
constexpr int kMaxApiBibleVerses = 100;

// How many verses `v` is: a merged verse ("17–18") counts each, and a psalm title is none.
int verseCount(const ReadingVerse &v)
{
    if (v.number.isEmpty() || v.continued)
        return 0;
    const QStringList ends = v.number.split(QChar(0x2013));
    return qMax(1, ends.last().toInt() - ends.first().toInt() + 1);
}

// The verses that fit in the `left` that this print may still have, which it counts down. `leftOut` says where the
// reading stops when they don't all fit.
QList<ReadingVerse> withinLimit(const QList<ReadingVerse> &verses, int &left, QString &leftOut)
{
    const bool none = left == 0;
    for (qsizetype i = 0; i < verses.size(); ++i) {
        const int count = verseCount(verses[i]);
        if (count <= left) {
            left -= count;
            continue;
        }
        const QStringList id = verses[i].id.split(u'.');   // "PSA.119.101"
        const int chapter = id.value(1).toInt(), verse = id.value(2).toInt();
        leftOut = QStringLiteral("Not printed from %1 on. One print can have at most %2 verses from API.Bible.")
                      .arg(formatReference({VerseRange{id.value(0), chapter, verse, chapter, verse}})).arg(kMaxApiBibleVerses);
        left = 0;
        return none ? QList<ReadingVerse>() : verses.first(i);   // a psalm title alone isn't worth printing
    }
    return verses;
}

// Returns each verse whole, even if a slide cuts it.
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

// Returns the words of a song, reading or text item. The other kinds have none. `apiVerses` is how many more verses
// from API.Bible this print may have. `leftOut` gets the line that says where a reading stops because of that.
PrintWords itemWords(const RenderedItem &item, int &apiVerses, QString &leftOut)
{
    PrintWords words;
    switch (item.item().kind) {
    case ServiceItem::Kind::Song:
        words = songWords(item.live);
        break;
    case ServiceItem::Kind::Scripture:
        words.detail = readingDetail(item);
        words.blocks = verseBlocks(item.expansion.fromApiBible ? withinLimit(item.expansion.verses, apiVerses, leftOut)
                                                               : item.expansion.verses);
        if (!leftOut.isEmpty())
            words.blocks << PrintBlock{{}, leftOut};
        // Some translations' attribution is only the abbreviation, which `detail` already has.
        if (item.expansion.attribution.trimmed() != printedTranslation(item.expansion))
            words.credits = item.expansion.attribution.split(u'\n', Qt::SkipEmptyParts);
        break;
    case ServiceItem::Kind::Text:
        words.blocks = blocksOf(playedSteps(item.live));
        break;
    case ServiceItem::Kind::Header:
    case ServiceItem::Kind::Presentation:
    case ServiceItem::Kind::Media:
    case ServiceItem::Kind::Placeholder:
        break;
    }
    words.title = item.item().title;
    return words;
}

// Returns why some or all of an item's words aren't on the sheet, or "" when none are missing.
QString missingWords(const RenderedItem &item)
{
    const ServiceItem::Kind kind = item.item().kind;
    const bool hasWords = kind != ServiceItem::Kind::Presentation && kind != ServiceItem::Kind::Media;
    return hasWords ? whyIncomplete(item) : QString();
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
    int apiVerses = kMaxApiBibleVerses;
    qint64 total = 0;
    for (const RenderedItem &item : items) {
        const ServiceItem &source = item.item();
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
        if (source.kind == ServiceItem::Kind::Song)
            sheet.songs << source.ref;
        if (!withWords)
            continue;
        if (const QString why = missingWords(item); !why.isEmpty())
            sheet.problems << QStringLiteral("\"%1\": %2").arg(source.title, why);
        QString leftOut;
        if (const PrintWords words = itemWords(item, apiVerses, leftOut); !words.blocks.isEmpty())
            sheet.words << words;
        if (!leftOut.isEmpty())
            sheet.problems << QStringLiteral("\"%1\": %2").arg(source.title, leftOut);
    }
    if (total > 0)
        sheet.total = durationText(total * 1000);
    return sheet;
}

PrintSheet songPrintSheet(const LiveItem &song, const TemplateSet &templates)
{
    PrintWords words = songWords(song);
    words.notPlayed = blocksNotPlayed(song, templates);
    return PrintSheet{.title = song.song.title, .words = {words}, .songs = {song.song.id}};
}

} // namespace visualis
